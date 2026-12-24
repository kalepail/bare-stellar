#!/bin/sh
# Rebuild deliverables byte-for-byte.
set -e
cd "$(dirname "$0")"
for n in core full; do
  python3 gen.py $n > fable-$n.wat
  python3 b.py fable-$n.wat                       # writes fable-$n.wasm in source order
  mv fable-$n.wasm fable-$n.src.wasm
  python3 opt.py apply fable-$n.src.wasm fable-$n.wasm "$(cat fable-$n.order)"
  rm -f fable-$n.src.wasm
  wasm-validate fable-$n.wasm
done
shasum -a 256 fable-core.wasm fable-full.wasm
