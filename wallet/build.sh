#!/bin/sh
# The program in pq/ for a web page: the same as build/pq, from the same source. Needs LLVM's clang and wasm-ld, binaryen and wabt.
# A page may not block, so wasm-opt gives the program a way to put its stack aside while poll waits, and nowhere else.
set -eu
cd "$(dirname "$0")/.."
LLVM=${LLVM:-/opt/homebrew/opt/llvm/bin}
OUT=${1:-wallet/public/pq.wasm}
FLAGS="-std=c11 -Oz -fno-inline-functions -ffreestanding -nostdinc -fno-stack-protector -Wall -Wextra -Werror -Wno-unused-function"
trap 'rm -f "$OUT.tmp"' EXIT
"$LLVM/clang" --target=wasm32 $FLAGS -mbulk-memory -msign-ext -nostdlib \
    -Wl,--no-entry,--gc-sections,--stack-first,-z,stack-size=1048576,--strip-all -o "$OUT.tmp" pq/pq.c
wasm-opt "$OUT.tmp" -Oz --enable-bulk-memory --enable-sign-ext --enable-mutable-globals --enable-nontrapping-float-to-int \
    --asyncify --pass-arg=asyncify-imports@sys.poll --pass-arg=asyncify-ignore-indirect --strip-target-features -o "$OUT"
# The contracts, to download. The pages show them too, so stop if those show others.
wrong() { echo "$1" >&2; exit 1; }
mkdir -p wallet/public/contracts
for c in 209:pq 199:examples/nothing-stored 181:examples/whole-key 143:examples/smallest 123:maker; do
    file=wallet/public/contracts/${c%%:*}.wasm
    wat2wasm "pq/${c#*:}.wat" -o "$file"
    test "$(wc -c < "$file")" -eq "${c%%:*}" || wrong "pq/${c#*:}.wat does not have ${c%%:*} bytes any more"
    bytes=$(od -An -v -tx1 "$file" | tr -s ' \n' ' ' | sed 's/^ //; s/ $//')
    test "${c%%:*}" = 123 || sed 's/<[^>]*>//g' wallet/public/wallets.html | grep -qF "$bytes" || wrong "wallet/public/wallets.html shows another contract than pq/${c#*:}.wat"
done
sed 's/<[^>]*>//g' wallet/pictures.html | grep -qF "$(od -An -v -tx1 wallet/public/contracts/209.wasm | tr -s ' \n' ' ' | sed 's/^ //; s/ $//')" || wrong "wallet/pictures.html shows another contract than pq/pq.wat"
grep -q "$(shasum -a 256 wallet/public/contracts/209.wasm | cut -c 1-64)" wallet/public/how.html || wrong "wallet/public/how.html shows another contract than pq/pq.wat"
