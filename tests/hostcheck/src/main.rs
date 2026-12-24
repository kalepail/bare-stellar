//! Run a raw Soroban wasm module in the real protocol 30 host and report what
//! it cost. See `USAGE`. Upload, create and invoke each go through
//! `e2e_invoke::invoke_host_function`, the function stellar-core calls, with an
//! enforced footprint, a module cache and protocol 30 cost parameters.

mod cost_params;

use ed25519_dalek::{Signer as _, SigningKey};
use sha2::{Digest, Sha256};
use soroban_env_host::{
    budget::{AsBudget, Budget},
    e2e_invoke::{
        entry_size_for_rent, invoke_host_function, invoke_host_function_in_recording_mode,
        RecordingInvocationAuthMode, TtlLedgerEntryMeta,
    },
    storage::{EntryWithLiveUntil, SnapshotSource},
    xdr::*,
    CompilationContext, Error, ErrorHandler, HostError, LedgerInfo, ModuleCache, Val,
};
use std::{cell::RefCell, collections::BTreeMap, fmt::Debug, process::exit, rc::Rc};

const USAGE: &str = "\
hostcheck <module.wasm> [options] [<function> [args...] [-- <function> [args...]]...]

With no function the module is only uploaded and created.
Several calls separated by `--` run in order against the same ledger state.

args:    42 (u32) | i32:-1 | u64:N | i64:N | u128:N | i128:N | bool:true | void
         sym:name | str:text | hex:00ff (bytes) | err:N (contract error)
         self (this contract) | source (the invoking account) | xlm (XLM's asset contract)
         acct:N | contract:N (addresses made of the byte N) | acct:HEX (of that key) | [a,b,c] (a vector) | code:FILE (that module's hash)
         val:HEX (any value, as XDR)
calls:   @N before a function name sends it from account N instead of the usual one
         xlm.NAME calls XLM's asset contract. spend TO AMOUNT is xlm.transfer [self,TO,AMOUNT] authorized by
         this contract's own __check_auth, with the sender's authorization for that call's contexts
         NAME.FUNCTION calls the contract NAME, see --with. agreed CALL sends it with everything it asks for from the
         sender, and from contracts whose __check_auth answers for the owner they store, and so on up to the sender.
         It prints who was asked for what: `asks WHO CALL`, and `  with CALL` for each call inside that one
         permit CALL (or: permit spend TO AMOUNT) sends nothing. Account 7 signs a permission for that call, with a
         real key, and every call after it carries that permission and no other. permit alone ends this
         hold CALL sends nothing either: it keeps what `agreed CALL` would send along. again CALL sends that with this call,
         and again:NAME CALL sends it as if NAME had agreed
         later N lets N ledgers pass
         fuzz N CALL tries N times to get CALL accepted with a damaged signature of the contracts under --signs
options: --ctor a,b,c   constructor args, comma separated
         --xlm N        create XLM's asset contract and give this contract N stroops before it is created
         --uncached     invoke as if uploaded in this same ledger (module cache miss)
         --costs        print the per-cost-type breakdown
         --upload-only  stop after upload
         --also FILE    upload this module too
         --with NAME=FILE[:a,b,c]  create this contract too, with these constructor args. NAME is then its address
         --with NAME=FILE#SALT,KEY[:a,b,c]  the same, created with this salt by the account with this key (both in hex)
         --with NAME=FILE#SALT,MAKER  the same, but MAKER, a contract named before, creates it: see pq/pq.wat
         --signs NAME=PROGRAM  when NAME is asked for agreement, `PROGRAM PAYLOAD` prints the signature, a value in hex
         --rich N       the accounts 7, 8 and 9 have N stroops each, instead of 100 XLM. Needs --xlm
         --state        print what every contract stores after each call
         --diag         print diagnostic events";

const PROTOCOL: u32 = 30;
// testnet, as of December 2026
const CPU_LIMIT: u64 = 400_000_000;
const MEM_LIMIT: u64 = 41_943_040;

fn limits() -> Limits {
    Limits::none()
}
fn enc<T: WriteXdr>(t: &T) -> Vec<u8> {
    t.to_xdr(limits()).unwrap()
}
fn die(msg: impl AsRef<str>) -> ! {
    eprintln!("{}", msg.as_ref());
    exit(2)
}

/// Same shape as core's `CoreCompilationContext`: unmetered compilation.
#[derive(Clone)]
struct Unmetered(Budget);
impl CompilationContext for Unmetered {}
impl AsBudget for Unmetered {
    fn as_budget(&self) -> &Budget {
        &self.0
    }
}
impl ErrorHandler for Unmetered {
    fn map_err<T, E: Debug>(&self, res: Result<T, E>) -> Result<T, HostError>
    where
        Error: From<E>,
    {
        res.map_err(HostError::from)
    }
    fn error(&self, error: Error, _: &str, _: &[Val]) -> HostError {
        HostError::from(error)
    }
}

fn params(p: &[(i64, i64)]) -> ContractCostParams {
    ContractCostParams(
        p.iter()
            .map(|(c, l)| ContractCostParamEntry {
                ext: ExtensionPoint::V0,
                const_term: *c,
                linear_term: *l,
            })
            .collect::<Vec<_>>()
            .try_into()
            .unwrap(),
    )
}
fn budget() -> Budget {
    Budget::try_from_configs(
        CPU_LIMIT,
        MEM_LIMIT,
        params(&cost_params::CPU),
        params(&cost_params::MEM),
    )
    .unwrap()
}

#[derive(Default)]
struct Ledger(RefCell<BTreeMap<LedgerKey, (LedgerEntry, Option<u32>)>>);
impl SnapshotSource for Ledger {
    fn get(&self, key: &Rc<LedgerKey>) -> Result<Option<EntryWithLiveUntil>, HostError> {
        Ok(self
            .0
            .borrow()
            .get(key.as_ref())
            .map(|(e, t)| (Rc::new(e.clone()), *t)))
    }
}

struct World {
    ledger: Rc<Ledger>,
    cache: ModuleCache,
    info: RefCell<LedgerInfo>,
    costs: bool,
    diag: bool,
    signs: Vec<(ScAddress, String)>,
}

/// One small change somewhere in a signature: a bit, a byte more or less, or one part in the place of another. Says which.
/// other: what the same wallet signed on another occasion, of which a part is used.
fn damage(v: &mut ScVal, other: &ScVal, any: &mut dyn FnMut(usize) -> usize) -> String {
    if let (ScVal::Map(Some(m)), ScVal::Map(Some(o))) = (&*v, other) { // a map: its values, and one of its keys may go
        let list = |m: &ScMap| ScVal::Vec(Some(ScVec(m.iter().map(|e| e.val.clone()).collect::<Vec<_>>().try_into().unwrap())));
        let mut keys: Vec<ScVal> = m.iter().map(|e| e.key.clone()).collect();
        let (mut mine, theirs) = (list(m), list(o));
        let said = damage(&mut mine, &theirs, any);
        let ScVal::Vec(Some(parts)) = mine else { return String::new() };
        while keys.len() > parts.len() { keys.remove(any(keys.len())); }
        let entries: Vec<ScMapEntry> = keys.into_iter().zip(parts.iter().cloned()).map(|(key, val)| ScMapEntry { key, val }).collect();
        *v = ScVal::Map(Some(ScMap(entries.try_into().unwrap())));
        return said;
    }
    let ScVal::Vec(Some(parts)) = v else { return String::new() };
    let ScVal::Vec(Some(others)) = other else { return String::new() };
    let mut said = String::new();
    let mut parts: Vec<ScVal> = parts.iter().cloned().collect();
    let i = any(parts.len());
    if any(12) == 0 {
        let j = any(parts.len());
        parts.swap(i, j);
        said = format!("parts {i} and {j} swapped");
    } else if any(12) == 0 {
        parts.remove(i);
        said = format!("part {i} left out");
    } else if any(6) == 0 {
        parts[i] = others[i].clone();
        said = format!("part {i} from another signature");
    } else {
        match &mut parts[i] {
            ScVal::Bytes(b) => {
                let mut bytes: Vec<u8> = b.to_vec();
                let (at, how) = (any(bytes.len()), any(22));
                said = format!("part {i}, byte {at} of {}, {}", bytes.len(), ["cut off there", "one more at the end", "one more there", "another value", "from there on another signature", "up to there another signature"].get(how).unwrap_or(&"one bit"));
                match how {
                    0 => bytes.truncate(at),
                    1 => bytes.push(any(256) as u8),
                    2 => bytes.insert(at, any(256) as u8),
                    3 => bytes[at] = any(256) as u8,
                    4 | 5 => {
                        if let ScVal::Bytes(o) = &others[i] {
                            let (a, b) = if how == 4 { (&bytes[..at], &o[at..]) } else { (&o[..at], &bytes[at..]) };
                            bytes = [a, b].concat();
                        }
                    }
                    _ => bytes[at] ^= 1 << any(8),
                }
                *b = ScBytes(bytes.try_into().unwrap());
            }
            ScVal::Address(ScAddress::Account(AccountId(PublicKey::PublicKeyTypeEd25519(k)))) => {
                k.0[any(32)] ^= 1 << any(8);
                said = format!("part {i}, one bit of the address");
            }
            ScVal::Address(ScAddress::Contract(ContractId(Hash(k)))) => {
                k[any(32)] ^= 1 << any(8);
                said = format!("part {i}, one bit of the address");
            }
            _ => (),
        }
    }
    *v = ScVal::Vec(Some(ScVec(parts.try_into().unwrap())));
    said
}

impl World {
    fn sign(&self, who: &ScAddress, program: &str, nonce: i64, tree: &SorobanAuthorizedInvocation) -> ScVal {
        let payload = Sha256::digest(enc(&HashIdPreimage::SorobanAuthorizationWithAddress(HashIdPreimageSorobanAuthorizationWithAddress {
            network_id: Hash(self.info.borrow().network_id),
            nonce,
            signature_expiration_ledger: 1100,
            address: who.clone(),
            invocation: tree.clone(),
        })));
        let words: Vec<&str> = program.split(' ').collect();
        let out = std::process::Command::new(words[0]).args(&words[1..]).arg(hex(&payload)).output().unwrap_or_else(|e| die(format!("{program}: {e}")));
        ScVal::from_xdr(unhex(String::from_utf8_lossy(&out.stdout).trim()), limits()).unwrap_or_else(|e| die(format!("{program}: {e}")))
    }
    /// Finds out what a call asks for, and grants what the sender can: their own part, and that of contracts that store
    /// them as the owner. Whatever is left out makes the call fail.
    fn agree(&self, hf: &HostFunction, source: &AccountId, nonce: &mut i64, asked: &mut dyn FnMut(&ScAddress, &SorobanAuthorizedInvocation)) -> Vec<SorobanAuthorizationEntry> {
        let sender = ScAddress::Account(source.clone());
        let found = invoke_host_function_in_recording_mode(
            &budget(),
            false,
            hf,
            source,
            RecordingInvocationAuthMode::recording(false, false),
            self.info.borrow().clone(),
            self.ledger.clone(),
            [0; 32],
            &mut vec![],
        );
        if let Some(e) = found.as_ref().map_or_else(|e| Some(e), |r| r.invoke_result.as_ref().err()) {
            println!("this fails whoever agrees: {:?}", e.error);
        }
        let mut todo: Vec<(ScAddress, SorobanAuthorizedInvocation)> = found
            .map(|r| r.auth)
            .unwrap_or_default()
            .into_iter()
            .map(|e| match e.credentials {
                SorobanCredentials::Address(a) => (a.address, e.root_invocation),
                _ => (sender.clone(), e.root_invocation),
            })
            .collect();
        let mut out = vec![];
        while let Some((who, tree)) = todo.pop() {
            asked(&who, &tree);
            if let Some((_, program)) = self.signs.iter().find(|(a, _)| *a == who) {
                *nonce += 1;
                let signature = self.sign(&who, program, *nonce, &tree);
                out.push(SorobanAuthorizationEntry {
                    credentials: SorobanCredentials::AddressV2(SorobanAddressCredentials {
                        address: who,
                        nonce: *nonce,
                        signature_expiration_ledger: 1100,
                        signature,
                    }),
                    root_invocation: tree,
                });
            } else if who == sender {
                out.push(SorobanAuthorizationEntry { credentials: SorobanCredentials::SourceAccount, root_invocation: tree });
            } else if let (ScAddress::Contract(_), Some(owner)) = (&who, self.owner_of(&who)) {
                let mut what = vec![];
                contexts(&tree, &mut what);
                *nonce += 1;
                out.push(SorobanAuthorizationEntry {
                    credentials: SorobanCredentials::Address(SorobanAddressCredentials {
                        address: who.clone(),
                        nonce: *nonce,
                        signature_expiration_ledger: 1100,
                        signature: ScVal::Void,
                    }),
                    root_invocation: tree,
                });
                let question = InvokeContractArgs {
                    contract_address: who,
                    function_name: ScSymbol("__check_auth".try_into().unwrap()),
                    args: what.try_into().unwrap(),
                };
                todo.push((owner, SorobanAuthorizedInvocation {
                    function: SorobanAuthorizedFunction::ContractFn(question),
                    sub_invocations: VecM::default(),
                }));
            }
        }
        out
    }
    /// The address a contract keeps under the key Void in its instance.
    fn owner_of(&self, contract: &ScAddress) -> Option<ScAddress> {
        let key = LedgerKey::ContractData(LedgerKeyContractData {
            contract: contract.clone(),
            key: ScVal::LedgerKeyContractInstance,
            durability: ContractDataDurability::Persistent,
        });
        let ledger = self.ledger.0.borrow();
        let LedgerEntryData::ContractData(d) = &ledger.get(&key)?.0.data else { return None };
        let ScVal::ContractInstance(i) = &d.val else { return None };
        match &i.storage.as_ref()?.iter().find(|e| e.key == ScVal::Void)?.val {
            ScVal::Address(a) => Some(a.clone()),
            _ => None,
        }
    }
    fn run(
        &self,
        label: &str,
        hf: HostFunction,
        footprint: Option<LedgerFootprint>,
        source: &AccountId,
        signed: Option<Vec<SorobanAuthorizationEntry>>,
    ) -> Result<ScVal, String> {
        // 1. Discover footprint and auth by simulation, unless given.
        let (footprint, auth) = match footprint {
            Some(f) => (f, vec![]),
            None => {
                let r = match invoke_host_function_in_recording_mode(
                    &budget(),
                    false,
                    &hf,
                    source,
                    match &signed {
                        Some(a) => RecordingInvocationAuthMode::Enforcing(a.clone()),
                        None => RecordingInvocationAuthMode::recording(false, false),
                    },
                    self.info.borrow().clone(),
                    self.ledger.clone(),
                    [0; 32],
                    &mut vec![],
                ) {
                    Ok(r) => r,
                    // Simulation gives up entirely when the budget runs out.
                    Err(e) => {
                        println!("{label}: FAILED {:?} (in simulation, no footprint)", e.error);
                        return Err(format!("{:?}", e.error));
                    }
                };
                let mut auth = signed.clone().unwrap_or(r.auth);
                if let (Err(e), None) = (&r.invoke_result, &signed) {
                    println!("{label}: simulation reports {:?}", e.error);
                    // A failed simulation returns no auth. Supply the source
                    // account's for the root call, otherwise a missing
                    // authorization would mask the real error below.
                    let function = match &hf {
                        HostFunction::CreateContractV2(a) => {
                            SorobanAuthorizedFunction::CreateContractV2HostFn(a.clone())
                        }
                        HostFunction::InvokeContract(a) => {
                            SorobanAuthorizedFunction::ContractFn(a.clone())
                        }
                        _ => unreachable!("only create and invoke are simulated"),
                    };
                    auth = vec![SorobanAuthorizationEntry {
                        credentials: SorobanCredentials::SourceAccount,
                        root_invocation: SorobanAuthorizedInvocation {
                            function,
                            sub_invocations: VecM::default(),
                        },
                    }];
                }
                (r.resources.footprint, auth)
            }
        };
        let resources = SorobanResources {
            footprint,
            instructions: CPU_LIMIT as u32,
            disk_read_bytes: 0,
            write_bytes: 0,
        };
        // 2. Run it the way core does.
        let enforce = |diag: bool| {
            let b = budget();
            let entries: Vec<_> = resources
                .footprint
                .read_only
                .iter()
                .chain(resources.footprint.read_write.iter())
                .map(|k| match self.ledger.0.borrow().get(k) {
                    None => (None, None),
                    Some((e, ttl)) => {
                        let x = enc(e);
                        let size = entry_size_for_rent(&budget(), e, x.len() as u32).unwrap();
                        let meta = ttl.map(|t| TtlLedgerEntryMeta {
                            live_until_ledger: t,
                            entry_size_for_rent: size,
                        });
                        (Some(x), meta)
                    }
                })
                .collect();
            let mut events = vec![];
            let res = invoke_host_function(
                &b,
                diag,
                enc(&hf),
                enc(&resources),
                &[],
                enc(source),
                auth.iter().map(enc).collect::<Vec<_>>().into_iter(),
                self.info.borrow().clone(),
                entries.into_iter(),
                vec![0u8; 32],
                &mut events,
                None,
                Some(self.cache.clone()),
            );
            (b, res, events)
        };
        let (b, res, _) = enforce(false);
        let (cpu, mem) = (
            b.get_cpu_insns_consumed().unwrap(),
            b.get_mem_bytes_consumed().unwrap(),
        );
        let (value, changes, events) = match res {
            Ok(r) => match r.encoded_invoke_result {
                Ok(v) => (
                    Ok(ScVal::from_xdr(v, limits()).unwrap()),
                    r.ledger_changes,
                    r.encoded_contract_events,
                ),
                Err(e) => (Err(e.error), vec![], vec![]),
            },
            Err(e) => (Err(e.error), vec![], vec![]),
        };
        match &value {
            Ok(v) => println!("{label}: ok {}", show(v)),
            Err(e) => println!("{label}: FAILED {e:?}"),
        }
        println!("  cpu {cpu}  mem {mem}");
        if value.is_err() || self.diag {
            // Re-run with diagnostics on: same metering, but keeps messages.
            for ev in enforce(true).2 {
                let ContractEventBody::V0(b) = &ev.event.body;
                if ev.event.type_ == ContractEventType::Diagnostic {
                    let t: Vec<_> = b.topics.iter().map(show).collect();
                    println!("  diag [{}] {}", t.join(", "), show(&b.data));
                }
            }
        }
        for (mode, keys) in [
            ("ro", &resources.footprint.read_only),
            ("rw", &resources.footprint.read_write),
        ] {
            for k in keys.iter() {
                println!("  {mode} {} ({} byte key)", show_key(k), enc(k).len());
            }
        }
        for e in &events {
            println!("  event {}", hex(e));
        }
        if self.costs {
            for ct in ContractCostType::variants() {
                let t = b.get_tracker(ct).unwrap();
                if t.iterations > 0 {
                    println!(
                        "  cost {:<32} n={:<5} in={:<8} cpu={:<9} mem={}",
                        ct.name(),
                        t.iterations,
                        t.inputs.map_or("-".into(), |i| i.to_string()),
                        t.cpu,
                        t.mem
                    );
                }
            }
        }
        // 3. Apply the changes.
        for c in changes {
            let key = LedgerKey::from_xdr(&c.encoded_key, limits()).unwrap();
            let ttl = c.ttl_change.as_ref().map(|t| t.new_live_until_ledger);
            let mut map = self.ledger.0.borrow_mut();
            if c.read_only {
                if let (Some((_, slot)), Some(t)) = (map.get_mut(&key), ttl) {
                    *slot = Some(t);
                }
            } else if let Some(v) = c.encoded_new_value {
                println!("  wrote {} bytes, live until {:?}", v.len(), ttl);
                map.insert(key, (LedgerEntry::from_xdr(v, limits()).unwrap(), ttl));
            } else {
                map.remove(&key);
            }
        }
        value.map_err(|e| format!("{e:?}"))
    }
}

fn hex(b: &[u8]) -> String {
    b.iter().map(|x| format!("{x:02x}")).collect()
}
fn unhex(s: &str) -> Vec<u8> {
    if s.len() % 2 != 0 {
        die("odd hex length");
    }
    (0..s.len())
        .step_by(2)
        .map(|i| u8::from_str_radix(&s[i..i + 2], 16).unwrap_or_else(|_| die("bad hex")))
        .collect()
}
fn show(v: &ScVal) -> String {
    match v {
        ScVal::Bytes(b) => format!("Bytes({})", hex(b.as_slice())),
        ScVal::Symbol(s) => format!("Symbol({})", s.0.to_utf8_string_lossy()),
        ScVal::String(s) => format!("String({:?})", s.0.to_utf8_string_lossy()),
        ScVal::Vec(Some(v)) => {
            format!("Vec[{}]", v.iter().map(show).collect::<Vec<_>>().join(", "))
        }
        ScVal::Map(Some(m)) => format!("Map{{{}}}", m.iter().map(|e| format!("{}: {}", show(&e.key), show(&e.val))).collect::<Vec<_>>().join(", ")),
        ScVal::Address(a) => format!("Address({a})"),
        v => format!("{v:?}"),
    }
}
fn show_key(k: &LedgerKey) -> String {
    match k {
        LedgerKey::ContractCode(c) => format!("ContractCode {}", hex(&c.hash.0)),
        LedgerKey::ContractData(d) => format!(
            "ContractData {:?} {} {}",
            d.durability,
            d.contract,
            show(&d.key)
        ),
        k => format!("{k:?}"),
    }
}

fn signer() -> SigningKey {
    SigningKey::from_bytes(&[7; 32])
}
fn account(n: u8) -> AccountId {
    AccountId(PublicKey::PublicKeyTypeEd25519(Uint256([n; 32])))
}
/// Splits at the commas that are not inside brackets.
fn split(s: &str) -> Vec<&str> {
    let (mut out, mut depth, mut from) = (vec![], 0, 0);
    for (i, c) in s.char_indices() {
        match c {
            '[' => depth += 1,
            ']' => depth -= 1,
            ',' if depth == 0 => {
                out.push(&s[from..i]);
                from = i + 1;
            }
            _ => (),
        }
    }
    if from < s.len() {
        out.push(&s[from..]);
    }
    out
}

type Names = BTreeMap<String, ScAddress>;
fn arg(s: &str, names: &Names) -> ScVal {
    if let Some(inner) = s.strip_prefix('[').and_then(|s| s.strip_suffix(']')) {
        let v: Vec<ScVal> = split(inner).iter().map(|s| arg(s, names)).collect();
        return ScVal::Vec(Some(ScVec(v.try_into().unwrap())));
    }
    let bad = || -> ! { die(format!("bad argument {s:?}\n{USAGE}")) };
    fn n<T: std::str::FromStr>(s: &str) -> T {
        s.parse().unwrap_or_else(|_| die(format!("bad number {s:?}")))
    }
    let Some((ty, v)) = s.split_once(':') else {
        return match s {
            "void" => ScVal::Void,
            _ => match names.get(s) {
                Some(a) => ScVal::Address(a.clone()),
                None => ScVal::U32(n(s)),
            },
        };
    };
    match ty {
        "acct" if v.len() == 64 => ScVal::Address(ScAddress::Account(AccountId(PublicKey::PublicKeyTypeEd25519(Uint256(unhex(v).try_into().unwrap()))))),
        "acct" => ScVal::Address(ScAddress::Account(account(n(v)))),
        "contract" => ScVal::Address(ScAddress::Contract(ContractId(Hash([n(v); 32])))),
        "u32" => ScVal::U32(n(v)),
        "i32" => ScVal::I32(n(v)),
        "u64" => ScVal::U64(n(v)),
        "i64" => ScVal::I64(n(v)),
        "u128" => {
            let x: u128 = n(v);
            ScVal::U128(UInt128Parts { hi: (x >> 64) as u64, lo: x as u64 })
        }
        "i128" => {
            let x: i128 = n(v);
            ScVal::I128(Int128Parts { hi: (x >> 64) as i64, lo: x as u64 })
        }
        "bool" => ScVal::Bool(n(v)),
        "val" => ScVal::from_xdr(unhex(v), limits()).unwrap_or_else(|_| bad()),
        "sym" => ScVal::Symbol(ScSymbol(v.try_into().unwrap_or_else(|_| bad()))),
        "str" => ScVal::String(ScString(v.try_into().unwrap_or_else(|_| bad()))),
        "code" => ScVal::Bytes(ScBytes(
            Sha256::digest(std::fs::read(v).unwrap_or_else(|e| die(format!("{v}: {e}")))).to_vec().try_into().unwrap(),
        )),
        "hex" => ScVal::Bytes(ScBytes(unhex(v).try_into().unwrap_or_else(|_| bad()))),
        "err" => ScVal::Error(ScError::Contract(n(v))),
        _ => bad(),
    }
}

/// A call the way the host describes it to a contract's __check_auth.
fn context(call: &InvokeContractArgs) -> ScVal {
    let sym = |s: &str| ScVal::Symbol(ScSymbol(s.try_into().unwrap()));
    let entry = |s: &str, val| ScMapEntry { key: sym(s), val };
    let parts = vec![
        entry("args", ScVal::Vec(Some(ScVec(call.args.clone())))),
        entry("contract", ScVal::Address(call.contract_address.clone())),
        entry("fn_name", ScVal::Symbol(call.function_name.clone())),
    ];
    ScVal::Vec(Some(ScVec(vec![sym("Contract"), ScVal::Map(Some(ScMap(parts.try_into().unwrap())))].try_into().unwrap())))
}
/// Every call in a tree, in the order the host lists them.
fn contexts(tree: &SorobanAuthorizedInvocation, out: &mut Vec<ScVal>) {
    if let SorobanAuthorizedFunction::ContractFn(f) = &tree.function {
        out.push(context(f));
    }
    tree.sub_invocations.iter().for_each(|s| contexts(s, out));
}

/// A value as it is written on the command line.
fn said(v: &ScVal, names: &BTreeMap<String, ScAddress>) -> String {
    match v {
        ScVal::Address(a) => (7..10).find(|n| *a == ScAddress::Account(account(*n))).map(|n| format!("acct:{n}"))
            .or_else(|| names.iter().find(|(n, x)| *x == a && *n != "source").map(|(n, _)| n.clone())).unwrap_or_else(|| a.to_string()),
        ScVal::I128(n) => format!("i128:{}", ((n.hi as i128) << 64) | n.lo as i128),
        ScVal::Symbol(s) => format!("sym:{}", s.0.to_string()),
        ScVal::Bytes(b) => format!("hex:{}", hex(&b.0)),
        ScVal::Vec(Some(v)) => format!("[{}]", v.iter().map(|x| said(x, names)).collect::<Vec<_>>().join(",")),
        ScVal::Void => "void".into(),
        _ => show(v),
    }
}
fn asks(who: &ScAddress, tree: &SorobanAuthorizedInvocation, depth: usize, names: &BTreeMap<String, ScAddress>, out: &mut Vec<String>) {
    let SorobanAuthorizedFunction::ContractFn(f) = &tree.function else { return };
    let who_or_with = if depth == 0 { format!("asks {}", said(&ScVal::Address(who.clone()), names)) } else { "  ".repeat(depth) + "with" };
    let args: String = f.args.iter().map(|a| " ".to_string() + &said(a, names)).collect();
    out.push(format!("{who_or_with} {}.{}{args}", said(&ScVal::Address(f.contract_address.clone()), names), f.function_name.0.to_string()));
    tree.sub_invocations.iter().for_each(|t| asks(who, t, depth + 1, names, out));
}

fn main() {
    let argv: Vec<String> = std::env::args().skip(1).collect();
    let (mut path, mut rest) = (None, vec![]);
    let (mut also, mut with, mut signs, mut show_state, mut rich) = (vec![], vec![], vec![], false, 1_000_000_000);
    let (mut costs, mut uncached, mut upload_only, mut diag, mut ctor, mut fund) =
        (false, false, false, false, None, None);
    let mut it = argv.into_iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "--costs" => costs = true,
            "--uncached" => uncached = true,
            "--upload-only" => upload_only = true,
            "--diag" => diag = true,
            "--ctor" => ctor = it.next(),
            "--state" => show_state = true,
            "--with" => with.push(it.next().unwrap_or_else(|| die(USAGE))),
            "--signs" => signs.push(it.next().unwrap_or_else(|| die(USAGE))),
            "--also" => also.push(it.next().unwrap_or_else(|| die(USAGE))),
            "--xlm" => fund = it.next(),
            "--rich" => rich = it.next().and_then(|n| n.parse().ok()).unwrap_or_else(|| die(USAGE)),
            "-h" | "--help" => {
                println!("{USAGE}");
                return;
            }
            _ if path.is_none() => path = Some(a),
            _ => rest.push(a),
        }
    }
    let path = path.unwrap_or_else(|| die(USAGE));
    let wasm = std::fs::read(&path).unwrap_or_else(|e| die(format!("{path}: {e}")));
    let hash: [u8; 32] = Sha256::digest(&wasm).into();

    let source = account(7);
    let ctx = Unmetered(
        Budget::try_from_configs(u64::MAX, u64::MAX, params(&[]), params(&[])).unwrap(),
    );
    let mut w = World {
        signs: vec![],
        ledger: Rc::default(),
        cache: ModuleCache::new(&ctx).unwrap(),
        info: RefCell::new(LedgerInfo {
            protocol_version: PROTOCOL,
            sequence_number: 1000,
            timestamp: 1_800_000_000,
            network_id: Sha256::digest(b"hostcheck").into(),
            base_reserve: 5_000_000,
            // testnet_settings_upgrade.json, state_archival
            min_temp_entry_ttl: 720,
            min_persistent_entry_ttl: 120_960,
            max_entry_ttl: 3_110_400,
        }),
        costs,
        diag,
    };

    println!("module {path}: {} bytes, sha256 {}", wasm.len(), hex(&hash));
    let code_key = LedgerKey::ContractCode(LedgerKeyContractCode { hash: Hash(hash) });
    let upload = HostFunction::UploadContractWasm(wasm.clone().try_into().unwrap());
    let fp = LedgerFootprint {
        read_only: VecM::default(),
        read_write: vec![code_key.clone()].try_into().unwrap(),
    };
    if w.run("upload", upload, Some(fp), &source, None).is_err() {
        exit(1)
    }
    if let Some((e, _)) = w.ledger.0.borrow().get(&code_key) {
        if let LedgerEntryData::ContractCode(c) = &e.data {
            let rent = entry_size_for_rent(&budget(), e, enc(e).len() as u32).unwrap();
            println!("  code entry: {} bytes xdr, {rent} bytes for rent", enc(e).len());
            if costs {
                println!("  {:?}", c.ext);
            }
        }
    }
    if upload_only {
        return;
    }
    if !uncached {
        w.cache
            .parse_and_cache_module_simple(&ctx, PROTOCOL, &wasm)
            .unwrap_or_else(|e| die(format!("module cache: {e:?}")));
    }
    for path in &also {
        let wasm = std::fs::read(path).unwrap_or_else(|e| die(format!("{path}: {e}")));
        let key = LedgerKey::ContractCode(LedgerKeyContractCode { hash: Hash(Sha256::digest(&wasm).into()) });
        let fp = LedgerFootprint {
            read_only: VecM::default(),
            read_write: vec![key].try_into().unwrap(),
        };
        let upload = HostFunction::UploadContractWasm(wasm.clone().try_into().unwrap());
        println!("module {path}: {} bytes", wasm.len());
        if w.run("upload", upload, Some(fp), &source, None).is_err() {
            exit(1)
        }
        if !uncached {
            w.cache
                .parse_and_cache_module_simple(&ctx, PROTOCOL, &wasm)
                .unwrap_or_else(|e| die(format!("module cache: {e:?}")));
        }
    }

    let src_addr = ScAddress::Account(source.clone());
    let contract_id = |p: &ContractIdPreimage| {
        ScAddress::Contract(ContractId(Hash(
            Sha256::digest(enc(&HashIdPreimage::ContractId(HashIdPreimageContractId {
                network_id: Hash(w.info.borrow().network_id),
                contract_id_preimage: p.clone(),
            })))
            .into(),
        )))
    };
    let preimage = ContractIdPreimage::Address(ContractIdPreimageFromAddress {
        address: src_addr.clone(),
        salt: Uint256([0; 32]),
    });
    let me = contract_id(&preimage);
    let native = ContractIdPreimage::Asset(Asset::Native);
    let xlm = contract_id(&native);
    let invoke = |contract: &ScAddress, name: &str, args: Vec<ScVal>| InvokeContractArgs {
        contract_address: contract.clone(),
        function_name: ScSymbol(name.try_into().unwrap_or_else(|_| die("name"))),
        args: args.try_into().unwrap(),
    };
    let mut names: Names = [("self", &me), ("source", &src_addr), ("xlm", &xlm)]
        .map(|(n, a)| (n.to_string(), a.clone()))
        .into();
    let (mut others, mut makers) = (vec![], std::collections::BTreeMap::new());
    for (i, w) in with.iter().enumerate() {
        let (name, rest) = w.split_once('=').unwrap_or_else(|| die(USAGE));
        let (file, args) = rest.split_once(':').unwrap_or((rest, ""));
        let (file, made) = file.split_once('#').map_or((file, None), |(f, m)| (f, m.split_once(',')));
        let word = |s: &str| -> [u8; 32] { unhex(s).try_into().unwrap_or_else(|_| die(USAGE)) };
        let maker = made.and_then(|(_, by)| names.get(by)).cloned(); // a contract that creates contracts, or else an account
        let by = match (&maker, made) {
            (None, Some((_, key))) => AccountId(PublicKey::PublicKeyTypeEd25519(Uint256(word(key)))),
            (Some(m), _) => makers.get(m).cloned().unwrap_or_else(|| die("the maker has to be created by an account")),
            _ => source.clone(),
        };
        let preimage = ContractIdPreimage::Address(ContractIdPreimageFromAddress {
            address: maker.clone().unwrap_or(ScAddress::Account(by.clone())),
            salt: Uint256(made.map_or([i as u8 + 1; 32], |(salt, _)| word(salt))),
        });
        names.insert(name.to_string(), contract_id(&preimage));
        println!("name {name} {}", contract_id(&preimage));
        makers.insert(contract_id(&preimage), by.clone());
        others.push((name, file, args, preimage, by, maker));
    }
    w.signs = signs
        .iter()
        .filter_map(|s| s.split_once('='))
        .map(|(n, p)| (names.get(n).unwrap_or_else(|| die(format!("no contract is called {n}"))).clone(), p.to_string()))
        .collect();
    println!("name self {me}\nname xlm {xlm}");
    let i128_of = |x: &str| arg(&format!("i128:{x}"), &names);
    let state = || {
        for (k, (e, _)) in w.ledger.0.borrow().iter() {
            let (LedgerEntryData::ContractData(d), LedgerKey::ContractData(_)) = (&e.data, k) else { continue };
            let Some((name, _)) = names.iter().find(|(n, a)| **a == d.contract && *n != "xlm") else { continue };
            match &d.val {
                ScVal::ContractInstance(i) => {
                    for e in i.storage.iter().flat_map(|m| m.iter()) {
                        println!("  state {name} instance {} = {}", show(&e.key), show(&e.val));
                    }
                }
                v if d.durability == ContractDataDurability::Persistent => println!("  state {name} {} = {}", show(&d.key), show(v)),
                _ => (),
            }
        }
    };
    let balances = || {
        for (k, (e, _)) in w.ledger.0.borrow().iter() {
            match (&e.data, k) {
                (LedgerEntryData::Account(a), _) => println!("  has {} {}", a.account_id, a.balance),
                (LedgerEntryData::ContractData(d), _) if d.contract == xlm => {
                    if let (ScVal::Vec(Some(key)), ScVal::Map(Some(m))) = (&d.key, &d.val) {
                        println!("  has {} {}", show(&key[1]), show(&m[0].val));
                    }
                }
                _ => (),
            }
        }
    };
    if let Some(n) = &fund {
        for a in [7, 8, 9].map(account) {
            // Account 7's own key is made up, so its permissions are signed by a second signer with a known secret.
            let extra = Signer {
                key: SignerKey::Ed25519(Uint256(signer().verifying_key().to_bytes())),
                weight: 1,
            };
            let signs = a == source && rest.iter().any(|x| x == "permit");
            let key = LedgerKey::Account(LedgerKeyAccount { account_id: a.clone() });
            let entry = LedgerEntry {
                last_modified_ledger_seq: 1,
                data: LedgerEntryData::Account(AccountEntry {
                    account_id: a,
                    balance: rich,
                    seq_num: SequenceNumber(1),
                    num_sub_entries: signs as u32,
                    inflation_dest: None,
                    flags: 0,
                    home_domain: Default::default(),
                    thresholds: Thresholds([1, 0, 0, 0]),
                    signers: if signs { vec![extra].try_into().unwrap() } else { VecM::default() },
                    ext: AccountEntryExt::V0,
                }),
                ext: LedgerEntryExt::V0,
            };
            w.ledger.0.borrow_mut().insert(key, (entry, None));
        }
        let sac = HostFunction::CreateContract(CreateContractArgs {
            contract_id_preimage: native,
            executable: ContractExecutable::StellarAsset,
        });
        let to_me = vec![ScVal::Address(src_addr.clone()), ScVal::Address(me.clone()), i128_of(n)];
        w.run("create XLM", sac, None, &source, None).unwrap();
        w.run("fund", HostFunction::InvokeContract(invoke(&xlm, "transfer", to_me)), None, &source, None).unwrap();
        balances();
    }
    let ctor_args: Vec<ScVal> = ctor
        .iter()
        .flat_map(|s| split(s))
        .map(|s| arg(s, &names))
        .collect();
    let create = HostFunction::CreateContractV2(CreateContractArgsV2 {
        contract_id_preimage: preimage,
        executable: ContractExecutable::Wasm(Hash(hash)),
        constructor_args: ctor_args.try_into().unwrap(),
    });
    if w.run("create", create, None, &source, None).is_err() {
        exit(1)
    };
    for (name, file, args, preimage, by, maker) in &others {
        let wasm = std::fs::read(file).unwrap_or_else(|e| die(format!("{file}: {e}")));
        let hash = Hash(Sha256::digest(&wasm).into());
        let key = LedgerKey::ContractCode(LedgerKeyContractCode { hash: hash.clone() });
        if !w.ledger.0.borrow().contains_key(&key) {
            let fp = LedgerFootprint { read_only: VecM::default(), read_write: vec![key].try_into().unwrap() };
            let upload = HostFunction::UploadContractWasm(wasm.clone().try_into().unwrap());
            w.run(&format!("upload {name}"), upload, Some(fp), &source, None).unwrap_or_else(|_| exit(1));
            w.cache.parse_and_cache_module_simple(&ctx, PROTOCOL, &wasm).unwrap_or_else(|e| die(format!("module cache: {e:?}")));
        }
        if let (Some(maker), ContractIdPreimage::Address(p)) = (maker, preimage) {
            // pq/pq.wat: ""(who created the maker, code, salt)
            let args = vec![ScVal::Address(ScAddress::Account(by.clone())), ScVal::Bytes(hash.0.to_vec().try_into().unwrap()), ScVal::Bytes(p.salt.0.to_vec().try_into().unwrap())];
            let make = HostFunction::InvokeContract(InvokeContractArgs { contract_address: maker.clone(), function_name: "".try_into().unwrap(), args: args.try_into().unwrap() });
            w.run(&format!("make {name}"), make, None, &source, None).unwrap_or_else(|_| exit(1));
            continue;
        }
        let create = HostFunction::CreateContractV2(CreateContractArgsV2 {
            contract_id_preimage: preimage.clone(),
            executable: ContractExecutable::Wasm(hash),
            constructor_args: split(args).iter().map(|s| arg(s, &names)).collect::<Vec<_>>().try_into().unwrap(),
        });
        w.run(&format!("create {name}"), create, None, by, None).unwrap_or_else(|_| exit(1));
    }
    if fund.is_some() {
        balances();
    }
    if show_state {
        state();
    }

    let mut failed = false;
    let mut nonce = 0;
    let mut held: Option<SorobanAuthorizationEntry> = None;
    let mut kept: Vec<SorobanAuthorizationEntry> = vec![];
    for call in rest.split(|a| a == "--").filter(|c| !c.is_empty()) {
        let label = format!("invoke {}", call.join(" "));
        if call[0] == "later" {
            w.info.borrow_mut().sequence_number += call[1].parse::<u32>().unwrap_or_else(|_| die("later N"));
            continue;
        }
        let (from, call) = match call[0].strip_prefix('@') {
            Some(n) => (account(n.parse().unwrap_or_else(|_| die("@N"))), &call[1..]),
            None => (source.clone(), call),
        };
        let mut names = names.clone();
        names.insert("source".into(), ScAddress::Account(from.clone()));
        let (fuzz, call) = if call[0] == "fuzz" { (call[1].parse().unwrap_or(0usize), &call[2..]) } else { (0, call) };
        let (hold, again) = (call[0] == "hold", call[0].strip_prefix("again").map(|n| n.trim_start_matches(':')));
        let (agreed, call) = if fuzz > 0 { (true, call) } else if hold || again.is_some() || call[0] == "agreed" { (again.is_none(), &call[1..]) } else { (false, call) };
        // `""` calls the export whose name is the empty string.
        let skip = if call[0] == "permit" { 2.min(call.len()) } else { 1 };
        let args: Vec<ScVal> = call[skip..].iter().map(|s| arg(s, &names)).collect();
        let root = |f: InvokeContractArgs| SorobanAuthorizedInvocation {
            function: SorobanAuthorizedFunction::ContractFn(f),
            sub_invocations: VecM::default(),
        };
        // XLM's transfer from this contract, and the question its __check_auth gets asked about it.
        let spend = |args: Vec<ScVal>| {
            let mut all = vec![ScVal::Address(me.clone())];
            all.extend(args);
            let transfer = invoke(&xlm, "transfer", all);
            let context = context(&transfer);
            (transfer, invoke(&me, "__check_auth", vec![context]))
        };
        nonce += 1;
        if call[0] == "permit" {
            held = match call.get(1).map(|s| s.as_str()) {
                None => None,
                Some(name) => {
                    let args = args.clone();
                    let (at, function) = name.split_once('.').unwrap_or(("self", name));
                    let at = names.get(at).unwrap_or_else(|| die(format!("no contract is called {at}")));
                    let what = if name == "spend" { spend(args).1 } else { invoke(at, function, args) };
                    // With the calls it makes that ask account 7 as well, such as the token's transfer.
                    let all = w.agree(&HostFunction::InvokeContract(what.clone()), &source, &mut nonce, &mut |_, _| ());
                    let what = all.into_iter().find(|e| name != "spend" && e.credentials == SorobanCredentials::SourceAccount).map_or(root(what), |e| e.root_invocation);
                    let payload: [u8; 32] = Sha256::digest(enc(&HashIdPreimage::SorobanAuthorization(
                        HashIdPreimageSorobanAuthorization {
                            network_id: Hash(w.info.borrow().network_id),
                            nonce,
                            signature_expiration_ledger: 1100,
                            invocation: what.clone(),
                        },
                    )))
                    .into();
                    let part = |sym: &str, b: &[u8]| ScMapEntry {
                        key: arg(&format!("sym:{sym}"), &names),
                        val: ScVal::Bytes(ScBytes(b.to_vec().try_into().unwrap())),
                    };
                    let one = ScVal::Map(Some(ScMap(
                        vec![
                            part("public_key", &signer().verifying_key().to_bytes()),
                            part("signature", &signer().sign(&payload).to_bytes()),
                        ]
                        .try_into()
                        .unwrap(),
                    )));
                    Some(SorobanAuthorizationEntry {
                        credentials: SorobanCredentials::Address(SorobanAddressCredentials {
                            address: src_addr.clone(),
                            nonce,
                            signature_expiration_ledger: 1100,
                            signature: ScVal::Vec(Some(ScVec(vec![one].try_into().unwrap()))),
                        }),
                        root_invocation: what,
                    })
                }
            };
            println!("{label}");
            continue;
        }
        let (target, signed) = if call[0] == "spend" {
            let (transfer, question) = spend(args);
            let auth = vec![
                SorobanAuthorizationEntry {
                    credentials: SorobanCredentials::Address(SorobanAddressCredentials {
                        address: me.clone(),
                        nonce,
                        signature_expiration_ledger: 1100,
                        signature: ScVal::Void,
                    }),
                    root_invocation: root(transfer.clone()),
                },
                held.clone().unwrap_or(SorobanAuthorizationEntry {
                    credentials: SorobanCredentials::SourceAccount,
                    root_invocation: root(question),
                }),
            ];
            (transfer, Some(auth))
        } else {
            let (target, name) = call[0].split_once('.').unwrap_or(("self", &call[0]));
            let target = names.get(target).unwrap_or_else(|| die(format!("no contract is called {target}")));
            (invoke(target, name, args), held.clone().map(|p| vec![p]))
        };
        let mut asked = vec![];
        let mut note = |who: &ScAddress, tree: &SorobanAuthorizedInvocation| asks(who, tree, 0, &names, &mut asked);
        let signed = if agreed { Some(w.agree(&HostFunction::InvokeContract(target.clone()), &from, &mut nonce, &mut note)) } else { signed };
        if hold {
            kept = signed.unwrap_or_default();
            println!("{label}");
            continue;
        }
        let signed = match again {
            None => signed,
            Some(name) => {
                let mut kept = kept.clone();
                for e in kept.iter_mut().filter(|_| !name.is_empty()) {
                    if let SorobanCredentials::AddressV2(a) = &mut e.credentials {
                        a.address = names.get(name).unwrap_or_else(|| die(format!("no contract is called {name}"))).clone();
                    }
                }
                Some(kept)
            }
        };
        if fuzz > 0 {
            let (hf, good) = (HostFunction::InvokeContract(target), signed.unwrap());
            let accepted = |auth: Vec<SorobanAuthorizationEntry>| {
                invoke_host_function_in_recording_mode(&budget(), false, &hf, &from, RecordingInvocationAuthMode::Enforcing(auth), w.info.borrow().clone(), w.ledger.clone(), [0; 32], &mut vec![])
                    .map_or(false, |r| r.invoke_result.is_ok())
            };
            let mut state = u64::from_be_bytes(Sha256::digest(good.iter().flat_map(enc).collect::<Vec<u8>>())[..8].try_into().unwrap()) | 1; // other damage for every signature
            let mut any = |n: usize| {
                state ^= state << 13;
                state ^= state >> 7;
                state ^= state << 17;
                (state >> 20) as usize % n.max(1)
            };
            let others: Vec<ScVal> = good
                .iter()
                .map(|e| match &e.credentials {
                    SorobanCredentials::AddressV2(a) => w.signs.iter().find(|(s, _)| *s == a.address).map_or(ScVal::Void, |(_, p)| w.sign(&a.address, p, a.nonce + 1000, &e.root_invocation)),
                    _ => ScVal::Void,
                })
                .collect();
            let (mut tried, mut wrong) = (0, 0);
            while tried < fuzz {
                let mut auth = good.clone();
                let mine: Vec<usize> = (0..auth.len()).filter(|i| matches!(&auth[*i].credentials, SorobanCredentials::AddressV2(a) if w.signs.iter().any(|(s, _)| *s == a.address))).collect();
                let i = mine[any(mine.len())];
                let SorobanCredentials::AddressV2(a) = &mut auth[i].credentials else { continue };
                let said = damage(&mut a.signature, &others[i], &mut any);
                if auth == good { continue }
                tried += 1;
                if accepted(auth) {
                    wrong += 1;
                    println!("  ACCEPTED: {said}");
                }
            }
            let fine = accepted(good.clone());
            println!("{label}: undamaged {}, {tried} damaged, {wrong} of them accepted", if fine { "accepted" } else { "REFUSED" });
            failed |= !fine || wrong > 0;
            continue;
        }
        failed |= w.run(&label, HostFunction::InvokeContract(target), None, &from, signed).is_err();
        asked.iter().for_each(|a| println!("  {a}"));
        if fund.is_some() {
            balances();
        }
        if show_state {
            state();
        }
    }
    if failed {
        exit(1)
    }
}
