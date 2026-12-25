# Tests of the older tweet-sized tokens

Two Rust programs test `fable-core.wasm` and `fable-full.wasm`, one folder up:

1. **`harness/`** links [`brson/soroban-token-fuzzer`](https://github.com/brson/soroban-token-fuzzer), unchanged, at commit `6f9a96bae084266e1cf9ba735260b7774d1d71f2`, with `soroban-sdk` 20.4.0 (`a2499dd`) and `soroban-env-host` 20.2.2 (`f035dda`). It runs 419 fixed cases and as many random ones as you ask for, three quarters of them likely calls and a quarter raw bytes. It fails if nothing ever succeeded, which the fuzzer alone would pass. Then come 11 checks of its own, which only report.
2. **`xaudit/`** makes 17 checks with crafted input: forging an allowance through a map or a vec as the receiver, values of the wrong type, carries between the two 64-bit halves of an amount, paying oneself, replacing an allowance with a shorter one. Five of them, marked `INFO`, only report.

Both passed for both tokens on 2026-12-24. `fable-core` sends no events, so the checks of events say `NO` for it.

The fuzzer has no license, so it is not copied into this repository. Cargo fetches it.

## Build and run

From `legacy/tweet-token/`:

```sh
./build.sh                                                  # needs wabt and python3
brotli -f -q 11 -w 16 -o fable-core.br fable-core.wasm      # 374 bytes. With -w 22 it is 375
shasum -a 256 -c SHA256SUMS

cd tests/harness
cargo run --release -- ../../fable-core.wasm 5000           # 20 seconds
cargo run --release -- ../../fable-full.wasm 5000

cd ../xaudit
cargo run --release -- ../../fable-core.wasm
cargo run --release -- ../../fable-full.wasm
```

`harness/fuzz.sh` lets libFuzzer look for inputs instead. `testnet.py` used the tokens on testnet with the old client, and does not run any more.
