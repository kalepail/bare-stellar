//! Extra honesty checks that neither fuzz_token nor Opus's audit make.
//! usage: xaudit token.wasm
use soroban_env_host::Compare;
use soroban_sdk::testutils::{Address as _, Events as _, Ledger as _};
use soroban_sdk::{token::Client, vec as sv, Address, Env, Error, IntoVal, Symbol, Val, Vec as SVec};
use std::panic::{catch_unwind, AssertUnwindSafe};
use token_fuzz_harness::Target;

struct T {
    env: Env,
    id: Address,
    w: [Address; 4],
}
impl T {
    fn new(t: &Target) -> T {
        let env = Env::default();
        env.budget().reset_unlimited();
        let w = [0; 4].map(|_| Address::generate(&env));
        let id = t.register(&env, &w[0]);
        env.mock_all_auths();
        T { env, id, w }
    }
    fn c(&self) -> Client<'_> {
        Client::new(&self.env, &self.id)
    }
    fn call(&self, f: &str, a: SVec<Val>) -> bool {
        matches!(self.env.try_invoke_contract::<Val, Error>(&self.id, &Symbol::new(&self.env, f), a), Ok(Ok(_)))
    }
    fn mint(&self, to: usize, a: i128) -> bool {
        self.call("mint", (&self.w[to], a).into_val(&self.env))
    }
    fn at(&self, n: u32) {
        self.env.ledger().with_mut(|l| l.sequence_number = n);
    }
}

fn main() {
    let t = Target::from_path(&std::env::args().nth(1).expect("wasm path")).unwrap();
    type F = fn(&Target) -> bool;
    let checks: Vec<(&str, F)> = vec![
        ("credit to a Vec `to` (allowance key) cannot forge an allowance", |t| {
            let x = T::new(t);
            let (c, w, e) = (x.c(), &x.w, &x.env);
            x.mint(1, 1000);
            x.mint(2, 1000);
            // every plausible key shape
            let shapes: [Val; 4] = [
                sv![e, w[1].to_val(), w[2].to_val()].to_val(),
                sv![e, w[2].to_val(), w[1].to_val()].to_val(),
                sv![e, w[1].to_string().to_val(), w[2].to_string().to_val()].to_val(),
                sv![e, w[2].to_string().to_val(), w[1].to_string().to_val()].to_val(),
            ];
            for s in shapes {
                let _ = x.call("transfer", sv![e, w[2].to_val(), s, 500i128.into_val(e)]);
                let _ = x.call("mint", sv![e, s, 500i128.into_val(e)]);
                let _ = x.call("transfer_from", sv![e, w[2].to_val(), w[2].to_val(), s, 0i128.into_val(e)]);
            }
            c.allowance(&w[1], &w[2]) == 0
                && c.allowance(&w[2], &w[1]) == 0
                && c.try_transfer_from(&w[2], &w[1], &w[2], &1).is_err()
                && c.balance(&w[1]) == 1000
        }),
        ("credit to non-address `to` (Void / bool / u32 / symbol) is rejected", |t| {
            let x = T::new(t);
            let e = &x.env;
            x.mint(1, 1000);
            let bad: [Val; 5] = [().into_val(e), false.into_val(e), true.into_val(e), 7u32.into_val(e), Symbol::new(e, "x").to_val()];
            bad.iter().all(|b| {
                !x.call("transfer", sv![e, x.w[1].to_val(), *b, 1i128.into_val(e)]) && !x.call("mint", sv![e, *b, 1i128.into_val(e)])
            }) && x.c().balance(&x.w[1]) == 1000
                && x.mint(1, 1)
        }),
        ("negative amounts rejected everywhere (small and 128-bit)", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            x.mint(1, i128::MAX);
            x.mint(2, 1000);
            c.approve(&w[1], &w[3], &i128::MAX, &100);
            [-1i128, -(1 << 60), i128::MIN, i128::MIN + 1, -(1i128 << 64)].iter().all(|n| {
                !x.mint(2, *n)
                    && c.try_transfer(&w[1], &w[2], n).is_err()
                    && c.try_burn(&w[1], n).is_err()
                    && c.try_approve(&w[1], &w[2], n, &100).is_err()
                    && c.try_transfer_from(&w[3], &w[1], &w[2], n).is_err()
                    && c.try_burn_from(&w[3], &w[1], n).is_err()
            }) && c.balance(&w[1]) == i128::MAX
                && c.balance(&w[2]) == 1000
                && c.allowance(&w[1], &w[3]) == i128::MAX
        }),
        ("non-i128 amounts rejected (u32, i64, u128, i256, void)", |t| {
            let x = T::new(t);
            let e = &x.env;
            x.mint(1, 1000);
            let bad: [Val; 5] = [5u32.into_val(e), 5i64.into_val(e), 5u128.into_val(e), soroban_sdk::I256::from_i32(e, 5).to_val(), ().into_val(e)];
            bad.iter().all(|b| {
                !x.call("mint", sv![e, x.w[1].to_val(), *b])
                    && !x.call("transfer", sv![e, x.w[1].to_val(), x.w[2].to_val(), *b])
                    && !x.call("burn", sv![e, x.w[1].to_val(), *b])
                    && !x.call("approve", sv![e, x.w[1].to_val(), x.w[2].to_val(), *b, 100u32.into_val(e)])
            }) && x.c().balance(&x.w[1]) == 1000
        }),
        ("overflow past i128::MAX rejected; overdraft rejected; exact boundaries work", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            x.mint(1, i128::MAX - 5)
                && !x.mint(1, 6)
                && x.mint(1, 5)
                && !x.mint(1, 1)
                && x.mint(2, 1)
                && c.try_transfer(&w[2], &w[1], &1).is_err()
                && c.try_transfer(&w[1], &w[2], &(i128::MAX - 1)).is_ok()
                && c.try_burn(&w[1], &2).is_err()
                && c.try_burn(&w[1], &1).is_ok()
                && c.try_burn(&w[2], &i128::MAX).is_ok()
                && (c.balance(&w[1]), c.balance(&w[2])) == (0, 0)
        }),
        ("carry/borrow across the 64-bit limb boundary", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            let a = (1i128 << 64) - 1;
            x.mint(1, a) && x.mint(1, 1) && c.balance(&w[1]) == 1i128 << 64 && c.try_transfer(&w[1], &w[2], &1).is_ok()
                && c.balance(&w[1]) == a && c.balance(&w[2]) == 1
                && x.mint(2, (1i128 << 100) + (1 << 56)) && c.try_transfer(&w[2], &w[1], &((1i128 << 100) + 2)).is_ok()
                && c.balance(&w[1]) == a + (1i128 << 100) + 2 && c.balance(&w[2]) == (1 << 56) - 1
        }),
        ("self-transfer and self-transfer_from keep the balance", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            x.mint(1, 100);
            c.approve(&w[1], &w[1], &60, &100);
            c.try_transfer(&w[1], &w[1], &100).is_ok() && c.try_transfer(&w[1], &w[1], &101).is_err()
                && c.try_transfer_from(&w[1], &w[1], &w[1], &50).is_ok()
                && c.try_transfer_from(&w[1], &w[1], &w[1], &11).is_err()
                && c.balance(&w[1]) == 100 && c.allowance(&w[1], &w[1]) == 10
        }),
        ("allowance is per (from, spender), directional, and capped", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            x.mint(1, 100);
            x.mint(2, 100);
            c.approve(&w[1], &w[2], &30, &100);
            c.allowance(&w[2], &w[1]) == 0 && c.allowance(&w[1], &w[3]) == 0
                && c.try_transfer_from(&w[1], &w[2], &w[1], &1).is_err()
                && c.try_transfer_from(&w[3], &w[1], &w[3], &1).is_err()
                && c.try_transfer_from(&w[2], &w[1], &w[3], &31).is_err()
                && c.try_burn_from(&w[2], &w[1], &31).is_err()
                && c.try_transfer_from(&w[2], &w[1], &w[3], &30).is_ok()
                && c.try_transfer_from(&w[2], &w[1], &w[3], &1).is_err()
                && (c.balance(&w[1]), c.balance(&w[3]), c.allowance(&w[1], &w[2])) == (70, 30, 0)
        }),
        ("re-approve replaces amount AND expiry (shorter expiry wins)", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            x.mint(1, 100);
            c.approve(&w[1], &w[2], &50, &1000);
            c.approve(&w[1], &w[2], &7, &10);
            let a = c.allowance(&w[1], &w[2]) == 7;
            x.at(10);
            let b = c.allowance(&w[1], &w[2]) == 7;
            x.at(11);
            a && b && c.allowance(&w[1], &w[2]) == 0 && c.try_transfer_from(&w[2], &w[1], &w[2], &1).is_err()
                && { c.approve(&w[1], &w[2], &9, &1000); c.allowance(&w[1], &w[2]) == 9 }
        }),
        ("expired allowance cannot be spent; re-approving an old expiry does not resurrect", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            x.mint(1, 100);
            c.approve(&w[1], &w[2], &50, &5);
            x.at(6);
            let dead = c.try_transfer_from(&w[2], &w[1], &w[2], &1).is_err() && c.try_burn_from(&w[2], &w[1], &1).is_err();
            let past = c.try_approve(&w[1], &w[2], &1, &5).is_err();
            dead && past && c.allowance(&w[1], &w[2]) == 0 && c.balance(&w[1]) == 100
        }),
        ("every mutator requires the right signer (no auth => rejected)", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            x.mint(1, 100);
            c.approve(&w[1], &w[2], &50, &100);
            x.env.set_auths(&[]);
            c.try_transfer(&w[1], &w[2], &1).is_err() && c.try_burn(&w[1], &1).is_err()
                && c.try_approve(&w[1], &w[2], &1, &100).is_err()
                && c.try_transfer_from(&w[2], &w[1], &w[2], &1).is_err()
                && c.try_burn_from(&w[2], &w[1], &1).is_err() && !x.mint(1, 1)
        }),
        ("views need no auth and never fail on unknown addresses", |t| {
            let x = T::new(t);
            x.env.set_auths(&[]);
            let (c, w) = (x.c(), &x.w);
            c.balance(&w[3]) == 0 && c.allowance(&w[3], &w[2]) == 0 && c.decimals() < 40 && c.name().len() > 0 && c.symbol().len() > 0
        }),
        ("INFO zero-amount ops on empty accounts / missing allowance succeed", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            c.try_transfer(&w[1], &w[2], &0).is_ok() && c.try_burn(&w[1], &0).is_ok()
                && c.try_transfer_from(&w[2], &w[1], &w[3], &0).is_ok() && c.try_burn_from(&w[2], &w[1], &0).is_ok()
        }),
        ("INFO approve with a non-u32 expiration is rejected", |t| {
            let x = T::new(t);
            let e = &x.env;
            let bad: [Val; 3] = [100i64.into_val(e), 100u64.into_val(e), ().into_val(e)];
            bad.iter().all(|b| !x.call("approve", sv![e, x.w[1].to_val(), x.w[2].to_val(), 5i128.into_val(e), *b]))
        }),
        ("INFO SEP-41 events: transfer/approve/mint/burn topics and data", |t| {
            let x = T::new(t);
            let (c, w, e) = (x.c(), &x.w, &x.env);
            let last = |x: &T| x.env.events().all().last().map(|(_, t, d)| (t, d));
            let eq = |a: Val, b: Val| e.host().compare(&a, &b).map(|o: std::cmp::Ordering| o.is_eq()).unwrap_or(false);
            let s = |n: &str| Symbol::new(e, n).to_val();
            let chk = |x: &T, topics: SVec<Val>, data: Val| match last(x) {
                Some((t, d)) => eq(t.to_val(), topics.to_val()) && eq(d, data),
                None => false,
            };
            let mut ok = true;
            x.mint(1, 100);
            ok &= chk(&x, sv![e, s("mint"), w[0].to_val(), w[1].to_val()], 100i128.into_val(e))
                || chk(&x, sv![e, s("mint"), w[1].to_val()], 100i128.into_val(e));
            c.transfer(&w[1], &w[2], &40);
            ok &= chk(&x, sv![e, s("transfer"), w[1].to_val(), w[2].to_val()], 40i128.into_val(e));
            c.approve(&w[1], &w[3], &30, &1000);
            ok &= chk(&x, sv![e, s("approve"), w[1].to_val(), w[3].to_val()], (30i128, 1000u32).into_val(e));
            c.transfer_from(&w[3], &w[1], &w[2], &10);
            ok &= chk(&x, sv![e, s("transfer"), w[1].to_val(), w[2].to_val()], 10i128.into_val(e));
            c.burn(&w[2], &1);
            ok &= chk(&x, sv![e, s("burn"), w[2].to_val()], 1i128.into_val(e));
            c.burn_from(&w[3], &w[1], &5);
            ok &= chk(&x, sv![e, s("burn"), w[1].to_val()], 5i128.into_val(e));
            ok
        }),
        ("INFO exactly one event per successful mutator, none on failure", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            let n = |x: &T| x.env.events().all().len();
            let mut k = n(&x);
            let mut one = |x: &T| { let m = n(x); let r = m == k + 1; k = m; r };
            x.mint(1, 100);
            let a = one(&x);
            c.transfer(&w[1], &w[2], &40);
            let b = one(&x);
            c.approve(&w[1], &w[3], &30, &1000);
            let d = one(&x);
            c.transfer_from(&w[3], &w[1], &w[2], &10);
            let f = one(&x);
            c.burn_from(&w[3], &w[1], &5);
            let g = one(&x);
            c.burn(&w[2], &1);
            let h = one(&x);
            a && b && d && f && g && h
        }),
        ("INFO a failed call leaves no event visible to SDK 20 test tooling", |t| {
            let x = T::new(t);
            let (c, w) = (x.c(), &x.w);
            x.mint(1, 100);
            let m = x.env.events().all().len();
            let _ = c.try_transfer(&w[1], &w[2], &4000);
            let _ = c.try_burn(&w[1], &4000);
            let _ = c.try_approve(&w[1], &w[2], &-5, &1000);
            x.env.events().all().len() == m
        }),
    ];
    let mut fail = 0;
    for (name, f) in checks {
        let r = catch_unwind(AssertUnwindSafe(|| f(&t)));
        let s = match r {
            Ok(true) => "yes",
            Ok(false) => "NO",
            Err(_) => "PANIC",
        };
        if s != "yes" && !name.starts_with("INFO") {
            fail += 1;
        }
        println!("  {name:<78} {s}");
    }
    println!("{}", if fail == 0 { "XAUDIT PASS (INFO rows are informational)" } else { "XAUDIT FAIL" });
    std::process::exit((fail != 0) as i32);
}
