#!/bin/bash
# Coverage-guided libFuzzer run:  [MODEL=1] ./fuzz.sh <token.wasm|native> [seconds=60] [libFuzzer args...]
# MODEL=1 decodes bytes with the model-biased generator; the default is the
# fuzzer author's own setup (Input::arbitrary) and needs far longer runs.
#
# Toolchain notes (Dec 2026, macOS):
#  * soroban-env-host 20.2.2 pins ethnum =1.5.0, which does not compile on the
#    nightlies tried here (2026-05-01, 2026-07-01, 2026-12-03), so stable 1.93 is
#    used with RUSTC_BOOTSTRAP=1.
#  * -s none: AddressSanitizer + the SDK's `ctor` statics fail to link here.
set -euo pipefail
cd "$(dirname "$0")"
[ $# -ge 1 ] || { sed -n 2,4p "$0"; exit 3; }
T=$1; SECS=${2:-60}; shift; [ $# -gt 0 ] && shift
if [ "$T" = native ]; then BIN=fuzz_native_token; NAME=native; else
  BIN=fuzz_wasm_token${MODEL:+_model}; NAME=$(basename "$T" .wasm)${MODEL:+-model}
  export TOKEN_WASM_PATH=$(cd "$(dirname "$T")" && pwd)/$(basename "$T"); fi
if ! command -v cargo-fuzz >/dev/null && [ ! -x tools/bin/cargo-fuzz ]; then
  cargo install cargo-fuzz --version 0.13.2 --locked --root "$PWD/tools"; fi
export PATH=$PWD/tools/bin:$PATH
RUSTC_BOOTSTRAP=1 cargo +1.93.0 fuzz build -s none "$BIN" 2>&1 | grep -E "^error|Finished" || true
mkdir -p "fuzz/corpus/$NAME" "fuzz/artifacts/$NAME"
# Raw bytes long enough to decode into several commands: a useful starting corpus.
python3 -I - "fuzz/corpus/$NAME" <<'PY'
import os, random, sys
r = random.Random(1)
for i in range(64):
    p = os.path.join(sys.argv[1], f"seed{i:02}")
    if not os.path.exists(p):
        open(p, "wb").write(r.randbytes(r.choice([256, 1024, 4096])))
PY
exec "fuzz/target/aarch64-apple-darwin/release/$BIN" "fuzz/corpus/$NAME" \
  -artifact_prefix="fuzz/artifacts/$NAME/" -max_total_time="$SECS" -max_len=4096 \
  -len_control=0 -timeout=30 "$@"
