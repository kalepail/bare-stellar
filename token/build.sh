#!/bin/sh
# build/token.wasm, which is what the tweet unpacks to, and build/token, the client that testnet.py uses.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
# Linux: no libc at all, and every segment on its own page, because some x86-64 loaders crash on one that starts mid-page.
[ "$(uname)" = Darwin ] && LINK="-Wl,-dead_strip,-x" || LINK="-static -nostdlib -fuse-ld=lld -Wl,--gc-sections,-s,-z,separate-loadable-segments"
wat2wasm token/token.wat -o build/token.wasm
clang -std=c11 -Oz -ffreestanding -nostdinc -fno-stack-protector -Wall -Wextra -Werror -Wno-unused-function $LINK -o build/token token/token.c
