#!/bin/sh
# The program in pq/ for a web page: the same as build/pq, from the same source. Needs LLVM's clang and wasm-ld, binaryen and wabt.
# A page may not block, so wasm-opt gives the program a way to put its stack aside while poll waits, and nowhere else.
set -eu
cd "$(dirname "$0")/.."
LLVM=${LLVM:-/opt/homebrew/opt/llvm/bin}
OUT=${1:-wallet/public/pq.wasm}
FLAGS="-std=c11 -Oz -ffreestanding -nostdinc -fno-stack-protector -Wall -Wextra -Werror -Wno-unused-function"
"$LLVM/clang" --target=wasm32 $FLAGS -mbulk-memory -msign-ext -nostdlib \
    -Wl,--no-entry,--gc-sections,--stack-first,-z,stack-size=1048576,--strip-all -o "$OUT.tmp" pq/pq.c
wasm-opt "$OUT.tmp" -Oz --enable-bulk-memory --enable-sign-ext --enable-mutable-globals --enable-nontrapping-float-to-int \
    --asyncify --pass-arg=asyncify-imports@sys.poll --pass-arg=asyncify-ignore-indirect -o "$OUT"
rm "$OUT.tmp"
wat2wasm pq/pq.wat -o "$OUT.tmp"
grep -q "$(shasum -a 256 "$OUT.tmp" | cut -c 1-64)" wallet/public/how.html || echo "wallet/public/how.html shows another contract than pq/pq.wat" >&2
rm "$OUT.tmp"
