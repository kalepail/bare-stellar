# Tweet-token verification suites

Two Rust harnesses verify the WASM builds in `contracts/tweet-token/`:

1. **`harness/`** — Links unmodified `brson/soroban-token-fuzzer` (pinned to commit `6f9a96bae084266e1cf9ba735260b7774d1d71f2`) against pinned `soroban-sdk 20.4.0` (`a2499dd`) and `soroban-env-host 20.2.2` (`f035dda`). Runs 419 directed cases + N randomized inputs (model-biased + raw `arbitrary` bytes), checks for vacuous passes, and runs 11 extra SEP-41 audit checks.
2. **`xaudit/`** — 17 crafted-input adversarial security checks (allowance forgery via `Map`/`Vec` credit targets, non-Address/non-i128/non-u32 Val injection, 64-bit limb carry/borrow, self-transfer, shorter-expiry overwrite, event isolation).

`brson/soroban-token-fuzzer` has no license and is not vendored in this repo. Cargo fetches commit `6f9a96bae084266e1cf9ba735260b7774d1d71f2` directly, or you can clone it separately:

```sh
git clone https://github.com/brson/soroban-token-fuzzer
git -C soroban-token-fuzzer checkout 6f9a96bae084266e1cf9ba735260b7774d1d71f2
```

## Build & Run

```sh
# Rebuild contracts & Brotli stream (note: -w 16 is required for 374 bytes; -w 22 gives 375)
cd contracts/tweet-token
./build.sh
brotli -q 11 -w 16 -o fable-core.br fable-core.wasm
shasum -a 256 -c SHA256SUMS

# Full fuzzer + 11-row audit
cd ../../tests/tweet-token/harness
cargo run --release -- ../../../contracts/tweet-token/fable-core.wasm 5000
cargo run --release -- ../../../contracts/tweet-token/fable-full.wasm 5000

# Crafted-input security audit
cd ../xaudit
cargo run --release -- ../../../contracts/tweet-token/fable-core.wasm
cargo run --release -- ../../../contracts/tweet-token/fable-full.wasm
```

Building both binaries with `cargo build --release` also enables all three local Rust runners in `site/server.mjs` (`http://127.0.0.1:4173/`).
