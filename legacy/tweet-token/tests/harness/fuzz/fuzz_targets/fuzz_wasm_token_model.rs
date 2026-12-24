#![no_main]
//! Same check as fuzz_wasm_token, but libFuzzer's bytes drive the model-biased
//! generator (balances, allowances and ledgers that line up) instead of
//! `Input::arbitrary`. Reaches deep states far sooner; every `Input` it builds
//! is one the plain target could also produce.
use libfuzzer_sys::{fuzz_target, Corpus};
use soroban_token_fuzzer::fuzz_token;
use std::sync::OnceLock;
use token_fuzz_harness::{gen, preflight, Target};

static TARGET: OnceLock<Target> = OnceLock::new();

fuzz_target!(|bytes: &[u8]| -> Corpus {
    let t = TARGET.get_or_init(|| {
        let p = std::env::var("TOKEN_WASM_PATH").expect("set TOKEN_WASM_PATH");
        let t = Target::from_path(&p).unwrap();
        let bad = preflight(&t.wasm).unwrap();
        assert!(bad.is_empty(), "{p}: {bad:?}");
        t
    });
    let input = gen::model(gen::Rng::Bytes(bytes));
    let r = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| fuzz_token(t.config(None), input.clone())));
    r.unwrap_or_else(|_| {
        eprintln!("{input:#?}");
        std::process::abort()
    })
});
