#![no_main]
//! TOKEN_WASM_PATH=/abs/token.wasm cargo +nightly fuzz run fuzz_wasm_token
use libfuzzer_sys::{fuzz_target, Corpus};
use soroban_token_fuzzer::{fuzz_token, Input};
use std::sync::OnceLock;
use token_fuzz_harness::{preflight, Target};

static TARGET: OnceLock<Target> = OnceLock::new();

fuzz_target!(|input: Input| -> Corpus {
    let t = TARGET.get_or_init(|| {
        let p = std::env::var("TOKEN_WASM_PATH").expect("set TOKEN_WASM_PATH");
        let t = Target::from_path(&p).unwrap();
        let bad = preflight(&t.wasm).unwrap();
        assert!(bad.is_empty(), "{p}: {bad:?}");
        t
    });
    fuzz_token(t.config(None), input)
});
