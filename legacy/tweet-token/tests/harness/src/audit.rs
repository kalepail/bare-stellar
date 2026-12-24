//! SEP-41 behaviour that `fuzz_token` does NOT check. Informational: none of
//! this affects the fuzzer verdict.
use crate::Target;
use soroban_sdk::testutils::{Address as _, Events as _};
use soroban_sdk::{token::Client, Address, Env, Error, IntoVal, Symbol, Val, Vec as SVec};
use std::panic::{catch_unwind, AssertUnwindSafe};

struct T {
    env: Env,
    id: Address,
    who: [Address; 4], // admin, a, b, c
}

impl T {
    fn new(t: &Target) -> T {
        let env = Env::default();
        env.budget().reset_unlimited();
        let who = [0; 4].map(|_| Address::generate(&env));
        let id = t.register(&env, &who[0]);
        env.mock_all_auths();
        T { env, id, who }
    }
    fn c(&self) -> Client<'_> {
        Client::new(&self.env, &self.id)
    }
    fn mint(&self, to: usize, a: i128) -> bool {
        let args: SVec<Val> = (&self.who[to], a).into_val(&self.env);
        matches!(self.env.try_invoke_contract::<Val, Error>(&self.id, &Symbol::new(&self.env, "mint"), args), Ok(Ok(_)))
    }
    /// Advance like the fuzzer: snapshot, purge the expired, keep-alive every hop.
    fn advance(self, n: u32) -> T {
        let (id, who) = (self.id.to_string(), self.who.clone().map(|w| w.to_string()));
        let s = |x: &soroban_sdk::String| {
            let mut b = vec![0; x.len() as usize];
            x.copy_into_slice(&mut b);
            b
        };
        let (id, who) = (s(&id), who.map(|w| s(&w)));
        let mut env = self.env;
        let mut left = n;
        loop {
            let d = left.min(4095);
            left -= d;
            let mut snap = env.to_snapshot();
            snap.ledger.sequence_number += d;
            let now = snap.ledger.sequence_number;
            snap.ledger.ledger_entries.retain(|(_, (_, l))| l.map_or(true, |l| l >= now));
            env = Env::from_snapshot(snap);
            env.budget().reset_unlimited();
            let a = |b: &[u8]| Address::from_string_bytes(&soroban_sdk::Bytes::from_slice(&env, b));
            let t = T { id: a(&id), who: [a(&who[0]), a(&who[1]), a(&who[2]), a(&who[3])], env: env.clone() };
            t.env.mock_all_auths();
            if left == 0 {
                return t;
            }
            let _ = t.c().try_allowance(&t.who[3], &t.who[3]);
        }
    }
    fn now(&self) -> u32 {
        self.env.ledger().sequence()
    }
}

pub fn run(t: &Target) -> Vec<(&'static str, Result<bool, String>)> {
    type F = fn(&Target) -> bool;
    let checks: [(&'static str, F); 11] = [
        ("mint succeeds with admin auth", |t| {
            let x = T::new(t);
            x.mint(1, 100) && x.c().balance(&x.who[1]) == 100
        }),
        ("mint WITHOUT any auth is rejected", |t| {
            let x = T::new(t);
            x.env.set_auths(&[]);
            !x.mint(1, 100)
        }),
        ("transfer / approve / transfer_from / burn / burn_from all work", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.who);
            x.mint(1, 100)
                && c.try_transfer(&w[1], &w[2], &40).is_ok()
                && c.try_approve(&w[1], &w[3], &30, &1000).is_ok()
                && c.allowance(&w[1], &w[3]) == 30
                && c.try_transfer_from(&w[3], &w[1], &w[2], &10).is_ok()
                && c.try_burn_from(&w[3], &w[1], &5).is_ok()
                && c.try_burn(&w[2], &1).is_ok()
                && (c.balance(&w[1]), c.balance(&w[2]), c.allowance(&w[1], &w[3])) == (45, 49, 15)
        }),
        ("full i128 range (mint i128::MAX and move it)", |t| {
            let x = T::new(t);
            x.mint(1, i128::MAX)
                && x.c().try_transfer(&x.who[1], &x.who[2], &i128::MAX).is_ok()
                && x.c().balance(&x.who[2]) == i128::MAX
        }),
        ("allowance usable AT expiration_ledger", |t| {
            let x = T::new(t);
            x.mint(1, 100);
            let ok = x.c().try_approve(&x.who[1], &x.who[2], &50, &(x.now() + 40)).is_ok();
            let x = x.advance(40);
            ok && x.c().allowance(&x.who[1], &x.who[2]) == 50
                && x.c().try_transfer_from(&x.who[2], &x.who[1], &x.who[3], &50).is_ok()
        }),
        ("allowance is 0 AFTER expiration_ledger", |t| {
            let x = T::new(t);
            let ok = x.c().try_approve(&x.who[1], &x.who[2], &50, &(x.now() + 40)).is_ok();
            let x = x.advance(41);
            ok && x.c().allowance(&x.who[1], &x.who[2]) == 0
        }),
        ("long allowance (100k ledgers) survives until it is used", |t| {
            let x = T::new(t);
            let ok = x.c().try_approve(&x.who[1], &x.who[2], &50, &(x.now() + 100_000)).is_ok();
            let x = x.advance(99_000);
            ok && x.c().allowance(&x.who[1], &x.who[2]) == 50
        }),
        ("approve(amount>0) in the past is rejected", |t| {
            let x = T::new(t).advance(20);
            x.c().try_approve(&x.who[1], &x.who[2], &50, &(x.now() - 1)).is_err()
        }),
        ("approve(0) in the past is accepted", |t| {
            let x = T::new(t).advance(20);
            x.c().try_approve(&x.who[1], &x.who[2], &0, &0).is_ok()
        }),
        ("contract cannot be re-initialised", |t| {
            let x = T::new(t);
            let Some((name, args)) = &t.init else { return true };
            let mut a: SVec<Val> = SVec::new(&x.env);
            for v in args {
                a.push_back(match v {
                    crate::Arg::Admin => (&x.who[2]).into_val(&x.env),
                    crate::Arg::Salt => soroban_sdk::BytesN::from_array(&x.env, &[0u8; 32]).into_val(&x.env),
                    crate::Arg::U32(n) => n.into_val(&x.env),
                    crate::Arg::Str(s) => soroban_sdk::String::from_str(&x.env, s).into_val(&x.env),
                });
            }
            !matches!(x.env.try_invoke_contract::<Val, Error>(&x.id, &Symbol::new(&x.env, name), a), Ok(Ok(_)))
        }),
        ("transfer emits a contract event", |t| {
            let x = T::new(t);
            x.mint(1, 5);
            let n = x.env.events().all().len();
            x.c().try_transfer(&x.who[1], &x.who[2], &5).is_ok() && x.env.events().all().len() > n
        }),
    ];
    checks
        .into_iter()
        .map(|(n, f)| {
            (n, catch_unwind(AssertUnwindSafe(|| f(t))).map_err(|p| crate::panic_text(&p)))
        })
        .collect()
}
