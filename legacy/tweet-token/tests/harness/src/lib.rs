//! Fuzz ANY token `.wasm` with the unmodified `soroban_token_fuzzer::fuzz_token`.
use soroban_env_host::events::Events as HostEvents;
use soroban_env_host::xdr::{ContractEventBody, ScVal};
use soroban_sdk::{Address, Bytes, BytesN, Env, Error, InvokeError, IntoVal, String as SStr, Symbol, TryFromVal, Val, Vec as SVec};
use soroban_token_fuzzer::{Config, ContractTokenOps, TokenAdminClient};
use std::cell::RefCell;
use std::collections::BTreeMap;
use std::rc::Rc;
use std::sync::Arc;

pub mod audit;
pub mod gen;

// ---------------------------------------------------------------- wasm preflight

#[derive(Clone, Debug)]
pub struct Export {
    pub name: String,
    pub params: usize,
    pub all_i64: bool,
}

/// Minimal reader for the function exports of a core wasm module.
pub fn exports(w: &[u8]) -> Result<Vec<Export>, String> {
    struct R<'a>(&'a [u8]);
    impl<'a> R<'a> {
        fn u8(&mut self) -> Result<u8, String> {
            let (b, r) = self.0.split_first().ok_or("truncated wasm")?;
            self.0 = r;
            Ok(*b)
        }
        fn leb(&mut self) -> Result<usize, String> {
            let (mut v, mut s) = (0u64, 0);
            loop {
                let b = self.u8()?;
                v |= ((b & 0x7f) as u64) << s;
                s += 7;
                if b & 0x80 == 0 {
                    return Ok(v as usize);
                }
                if s > 35 {
                    return Err("bad LEB128".into());
                }
            }
        }
        fn take(&mut self, n: usize) -> Result<&'a [u8], String> {
            if n > self.0.len() {
                return Err("truncated wasm".into());
            }
            let (a, b) = self.0.split_at(n);
            self.0 = b;
            Ok(a)
        }
        fn name(&mut self) -> Result<String, String> {
            let n = self.leb()?;
            Ok(String::from_utf8_lossy(self.take(n)?).into_owned())
        }
    }
    if w.len() < 8 || &w[..4] != b"\0asm" {
        return Err("not a wasm module (bad magic)".into());
    }
    let mut r = R(&w[8..]);
    let (mut types, mut funcs, mut out) = (vec![], vec![], vec![]);
    while !r.0.is_empty() {
        let id = r.u8()?;
        let n = r.leb()?;
        let mut s = R(r.take(n)?);
        match id {
            1 => {
                for _ in 0..s.leb()? {
                    s.u8()?;
                    let n = s.leb()?;
                    let p = s.take(n)?.to_vec();
                    let n = s.leb()?;
                    let q = s.take(n)?.to_vec();
                    types.push((p, q));
                }
            }
            2 => {
                for _ in 0..s.leb()? {
                    s.name()?;
                    s.name()?;
                    match s.u8()? {
                        0 => funcs.push(s.leb()?),
                        k => return Err(format!("import kind {k} is not a function")),
                    }
                }
            }
            3 => {
                for _ in 0..s.leb()? {
                    funcs.push(s.leb()?)
                }
            }
            7 => {
                for _ in 0..s.leb()? {
                    let name = s.name()?;
                    let kind = s.u8()?;
                    let i = s.leb()?;
                    if kind == 0 {
                        let (p, q) = funcs.get(i).and_then(|t| types.get(*t)).ok_or("bad index")?;
                        out.push(Export {
                            name,
                            params: p.len(),
                            all_i64: p.iter().chain(q).all(|t| *t == 0x7e) && q.len() == 1,
                        });
                    }
                }
            }
            _ => {}
        }
    }
    Ok(out)
}

/// What `fuzz_token` calls. `mint` must have this exact name: the fuzzer signs
/// auth entries for the literal function name "mint" with args (to, amount).
pub const REQUIRED: [(&str, usize); 11] = [
    ("allowance", 2),
    ("approve", 4),
    ("balance", 1),
    ("burn", 2),
    ("burn_from", 3),
    ("decimals", 0),
    ("mint", 2),
    ("name", 0),
    ("symbol", 0),
    ("transfer", 3),
    ("transfer_from", 4),
];

/// Problems that would stop the fuzzer from exercising the token at all.
pub fn preflight(wasm: &[u8]) -> Result<Vec<String>, String> {
    let ex = exports(wasm)?;
    let mut bad = vec![];
    for (name, n) in REQUIRED {
        match ex.iter().find(|e| e.name == name) {
            None => bad.push(format!("missing export `{name}`")),
            Some(e) if e.params != n => {
                bad.push(format!("`{name}` takes {} params, needs {n}", e.params))
            }
            Some(e) if !e.all_i64 => bad.push(format!("`{name}` is not (i64..)->i64")),
            _ => {}
        }
    }
    Ok(bad)
}

// ---------------------------------------------------------------- target

#[derive(Clone, Debug)]
pub enum Arg {
    Admin,
    /// The deployment salt (32 zero bytes). Using it anywhere makes the harness
    /// deploy *from the admin address* with that salt, for tokens that check
    /// `get_contract_id(admin, salt) == current_contract_address()`.
    Salt,
    U32(u32),
    Str(String),
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Reregister {
    /// Do nothing: `Env::from_snapshot` already carries the instance (with its
    /// storage) and the code. The contract must keep its own TTL alive, as on
    /// a real network.
    Preserve,
    /// `register_contract_wasm(Some(id), wasm)`. WIPES instance storage and
    /// sets the instance TTL to sequence+1. Only here to demonstrate that.
    Replace,
}

#[derive(Clone, Debug)]
pub struct Target {
    pub wasm: Arc<Vec<u8>>,
    pub init: Option<(String, Vec<Arg>)>,
    pub reregister: Reregister,
    /// Lift the host budget from the config hooks. Off by default, because the
    /// fuzzer itself leaves the 100M-insn / 40MB default in force during setup
    /// and during every post-advance assertion pass (~30 calls).
    pub unlimited_budget: bool,
}

impl Target {
    /// `TOKEN_INIT`: `auto` (default), `none`, or `name:arg,arg` where an arg is
    /// `admin`, `salt`, `u32:N` or `str:S`. An empty name (`:admin`) is allowed.
    pub fn new(wasm: Vec<u8>) -> Result<Target, String> {
        let spec = std::env::var("TOKEN_INIT").unwrap_or_else(|_| "auto".into());
        let init = match spec.as_str() {
            "none" => None,
            "auto" => Self::auto_init(&exports(&wasm)?)?,
            s => Some(Self::parse_init(s)?),
        };
        let reregister = match std::env::var("TOKEN_REREGISTER").as_deref() {
            Err(_) | Ok("preserve") => Reregister::Preserve,
            Ok("replace") => Reregister::Replace,
            Ok(o) => return Err(format!("TOKEN_REREGISTER={o}: want preserve|replace")),
        };
        let unlimited_budget = match std::env::var("TOKEN_BUDGET").as_deref() {
            Err(_) | Ok("default") => false,
            Ok("unlimited") => true,
            Ok(o) => return Err(format!("TOKEN_BUDGET={o}: want default|unlimited")),
        };
        Ok(Target { wasm: Arc::new(wasm), init, reregister, unlimited_budget })
    }

    pub fn from_path(p: &str) -> Result<Target, String> {
        Self::new(std::fs::read(p).map_err(|e| format!("{p}: {e}"))?)
    }

    fn parse_init(s: &str) -> Result<(String, Vec<Arg>), String> {
        let (name, args) = s.split_once(':').unwrap_or((s, ""));
        let args = args
            .split(',')
            .filter(|a| !a.is_empty())
            .map(|a| match a.split_once(':') {
                None if a == "admin" => Ok(Arg::Admin),
                None if a == "salt" => Ok(Arg::Salt),
                Some(("u32", n)) => n.parse().map(Arg::U32).map_err(|e| e.to_string()),
                Some(("str", v)) => Ok(Arg::Str(v.into())),
                _ => Err(format!("bad TOKEN_INIT arg `{a}`")),
            })
            .collect::<Result<_, _>>()?;
        Ok((name.into(), args))
    }

    /// First initializer-looking export wins; anything unrecognised is an error
    /// rather than a silent skip, since an uninitialised token fuzzes vacuously.
    fn auto_init(ex: &[Export]) -> Result<Option<(String, Vec<Arg>)>, String> {
        for name in ["initialize", "init", "", "__constructor"] {
            if let Some(e) = ex.iter().find(|e| e.name == name) {
                let args = match e.params {
                    0 => vec![],
                    1 => vec![Arg::Admin],
                    4 => vec![Arg::Admin, Arg::U32(7), Arg::Str("token".into()), Arg::Str("TKN".into())],
                    n => return Err(format!("`{name}` takes {n} params; set TOKEN_INIT")),
                };
                return Ok(Some((name.into(), args)));
            }
        }
        let extra: Vec<_> = ex
            .iter()
            .filter(|e| e.name != "_" && !REQUIRED.iter().any(|r| r.0 == e.name))
            .collect();
        match extra[..] {
            [] => Ok(None),
            [e] if e.params == 1 => Ok(Some((e.name.clone(), vec![Arg::Admin]))),
            [e] if e.params == 2 => Ok(Some((e.name.clone(), vec![Arg::Admin, Arg::Salt]))),
            _ => Err(format!(
                "cannot tell which export initializes the token ({}); set TOKEN_INIT, or TOKEN_INIT=none",
                extra.iter().map(|e| format!("`{}`/{}", e.name, e.params)).collect::<Vec<_>>().join(", ")
            )),
        }
    }

    pub fn register(&self, env: &Env, admin: &Address) -> Address {
        if self.unlimited_budget {
            env.budget().reset_unlimited();
        }
        let wasm = Bytes::from_slice(env, &self.wasm);
        let salted = matches!(&self.init, Some((_, a)) if a.iter().any(|x| matches!(x, Arg::Salt)));
        let salt = BytesN::from_array(env, &[0u8; 32]);
        let id = if salted {
            // Only the deployment itself runs in recording-auth mode.
            let hash = env.deployer().upload_contract_wasm(wasm);
            let prev = env.host().snapshot_auth_manager().unwrap();
            env.host().switch_to_recording_auth(true).unwrap();
            let id = env.deployer().with_address(admin.clone(), salt.clone()).deploy(hash);
            env.host().set_auth_manager(prev).unwrap();
            id
        } else {
            env.register_contract_wasm(None, wasm)
        };
        if let Some((name, args)) = &self.init {
            let mut a: SVec<Val> = SVec::new(env);
            for x in args {
                a.push_back(match x {
                    Arg::Admin => admin.into_val(env),
                    Arg::Salt => salt.into_val(env),
                    Arg::U32(n) => n.into_val(env),
                    Arg::Str(s) => SStr::from_str(env, s).into_val(env),
                });
            }
            // No auths are mocked: an initializer that needs auth fails here.
            let r = env.try_invoke_contract::<Val, Error>(&id, &Symbol::new(env, name), a);
            assert!(matches!(r, Ok(Ok(_))), "initializer `{name}` failed: {r:?}");
        }
        id
    }

    pub fn config(&self, stats: Option<Rc<RefCell<Stats>>>) -> Config {
        Config::contract(WasmOps { t: self.clone(), stats, tap: RefCell::new(None) })
    }
}

// ---------------------------------------------------------------- stats

/// Per-method counts taken from the host's own diagnostic events, so observing
/// the run never calls the contract or touches its TTLs.
#[derive(Default, Clone, Debug)]
pub struct Stats {
    /// name -> (attempts, successes, successes with a non-zero amount)
    pub calls: BTreeMap<String, (u64, u64, u64)>,
    pub keepalives: u64,
}

pub const MUTATORS: [&str; 6] = ["mint", "approve", "transfer", "transfer_from", "burn", "burn_from"];

impl Stats {
    pub fn merge(&mut self, o: &Stats) {
        for (k, v) in &o.calls {
            let e = self.calls.entry(k.clone()).or_default();
            e.0 += v.0;
            e.1 += v.1;
            e.2 += v.2;
        }
        self.keepalives += o.keepalives;
    }

    /// Mutators that never once succeeded with a non-zero amount.
    pub fn never_succeeded(&self) -> Vec<&'static str> {
        MUTATORS.into_iter().filter(|m| self.calls.get(*m).map_or(true, |c| c.2 == 0)).collect()
    }

    fn absorb(&mut self, ev: &HostEvents) {
        let mut pending: Option<(String, bool)> = None;
        for e in &ev.0 {
            let ContractEventBody::V0(b) = &e.event.body;
            let sym = |i: usize| match b.topics.get(i) {
                Some(ScVal::Symbol(s)) => s.to_string(),
                _ => String::new(),
            };
            match sym(0).as_str() {
                "fn_call" => {
                    let name = sym(2);
                    if MUTATORS.contains(&name.as_str()) {
                        // approve(from, spender, amount, exp); amount is last elsewhere
                        let amt = match &b.data {
                            ScVal::Vec(Some(v)) if name == "approve" => v.get(2),
                            ScVal::Vec(Some(v)) => v.last(),
                            _ => None,
                        };
                        let nz = matches!(amt, Some(ScVal::I128(p)) if p.hi != 0 || p.lo != 0);
                        self.calls.entry(name.clone()).or_default().0 += 1;
                        pending = Some((name, nz));
                    }
                }
                "fn_return" if !e.failed_call && !matches!(b.data, ScVal::Error(_)) => {
                    if pending.as_ref().map_or(false, |p| p.0 == sym(1)) {
                        let (name, nz) = pending.take().unwrap();
                        let c = self.calls.entry(name).or_default();
                        c.1 += 1;
                        c.2 += nz as u64;
                    }
                }
                _ => {}
            }
        }
    }
}

// ---------------------------------------------------------------- fuzzer glue

thread_local! {
    static BUDGET: RefCell<Option<soroban_env_host::budget::Budget>> = const { RefCell::new(None) };
}

/// Call from the panic hook. `Env::drop` walks storage through the metered
/// budget and unwraps; if the panic was itself a budget failure, that second
/// panic during unwinding aborts the process and the report is lost.
pub fn rescue_budget() {
    let _ = BUDGET.try_with(|b| {
        if let Some(b) = b.try_borrow().ok().as_ref().and_then(|b| b.as_ref()) {
            let _ = b.reset_unlimited();
        }
    });
}

fn track(env: &Env) {
    BUDGET.with(|b| *b.borrow_mut() = Some(env.host().budget_cloned()));
}

struct WasmOps {
    t: Target,
    stats: Option<Rc<RefCell<Stats>>>,
    /// The Env of the current transaction; its events are read once it ends.
    tap: RefCell<Option<Env>>,
}

impl ContractTokenOps for WasmOps {
    fn register_contract_init(&self, env: &Env, admin: &Address) -> Address {
        track(env);
        self.t.register(env, admin)
    }

    fn reregister_contract(&self, env: &Env, id: &Address) {
        track(env);
        // First hop after a transaction: `tap` still holds that transaction's Env.
        if let (Some(s), Some(prev)) = (&self.stats, self.tap.borrow_mut().take()) {
            s.borrow_mut().absorb(&prev.host().get_events().unwrap());
        }
        if self.t.unlimited_budget {
            env.budget().reset_unlimited();
        }
        if self.t.reregister == Reregister::Replace {
            env.register_contract_wasm(Some(id), Bytes::from_slice(env, &self.t.wasm));
        }
    }

    fn new_admin_client<'a>(&self, env: &Env, id: &Address) -> Box<dyn TokenAdminClient<'a> + 'a> {
        if self.stats.is_some() {
            *self.tap.borrow_mut() = Some(env.clone());
        }
        Box::new(WasmAdmin { env: env.clone(), id: id.clone() })
    }

    // Same call the fuzzer's default makes; only the failure message is better.
    fn keep_contracts_alive(&self, env: &Env, id: &Address) {
        use soroban_sdk::testutils::Address as _;
        if let Some(s) = &self.stats {
            s.borrow_mut().keepalives += 1;
        }
        let r = soroban_sdk::token::Client::new(env, id)
            .try_allowance(&Address::generate(env), &Address::generate(env));
        assert!(
            r.is_ok(),
            "keep_contracts_alive: allowance() failed at ledger {} (instance/code TTL not extended?): {r:?}",
            env.ledger().sequence()
        );
    }
}

struct WasmAdmin {
    env: Env,
    id: Address,
}

impl<'a> TokenAdminClient<'a> for WasmAdmin {
    fn try_mint(
        &self,
        to: &Address,
        amount: &i128,
    ) -> Result<Result<(), <() as TryFromVal<Env, Val>>::Error>, Result<Error, InvokeError>> {
        // What a generated client's `try_mint` expands to.
        let args: SVec<Val> = (to, *amount).into_val(&self.env);
        self.env.try_invoke_contract(&self.id, &Symbol::new(&self.env, "mint"), args)
    }
}

// ---------------------------------------------------------------- reference token

#[cfg(feature = "example")]
pub use example::ExampleOps;

#[cfg(feature = "example")]
mod example {
    use super::*;

    /// `example-token`, native, wired exactly like fuzz_targets/fuzz_example_token.rs.
    pub struct ExampleOps;
    struct ExampleAdmin<'a>(example_token::TokenClient<'a>);

    impl ContractTokenOps for ExampleOps {
        fn register_contract_init(&self, env: &Env, admin: &Address) -> Address {
            let id = env.register_contract(None, example_token::contract::Token);
            let r = example_token::TokenClient::new(env, &id).try_initialize(
                admin,
                &10,
                &SStr::from_str(env, "token"),
                &SStr::from_str(env, "TKN"),
            );
            assert!(r.is_ok());
            id
        }
        fn reregister_contract(&self, env: &Env, id: &Address) {
            env.register_contract(Some(id), example_token::contract::Token);
        }
        fn new_admin_client<'a>(&self, env: &Env, id: &Address) -> Box<dyn TokenAdminClient<'a> + 'a> {
            Box::new(ExampleAdmin(example_token::TokenClient::new(env, id)))
        }
    }

    impl<'a> TokenAdminClient<'a> for ExampleAdmin<'a> {
        fn try_mint(
            &self,
            to: &Address,
            amount: &i128,
        ) -> Result<Result<(), <() as TryFromVal<Env, Val>>::Error>, Result<Error, InvokeError>> {
            self.0.try_mint(to, amount)
        }
    }
}

pub fn panic_text(p: &Box<dyn std::any::Any + Send>) -> String {
    p.downcast_ref::<String>()
        .cloned()
        .or_else(|| p.downcast_ref::<&str>().map(|s| s.to_string()))
        .unwrap_or_else(|| "non-string panic".into())
}
