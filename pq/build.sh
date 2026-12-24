#!/bin/sh
# The client of the pq wallet, build/pq. The contract's bytes are in pq.c: test.py checks that they are what pq.wat says.
# Needs clang, and on Linux lld.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
# Linux: no libc at all, and every segment on its own page, because some x86-64 loaders crash on one that starts mid-page.
[ "$(uname)" = Darwin ] && LINK="-Wl,-dead_strip,-x" || LINK="-static -nostdlib -fuse-ld=lld -Wl,--gc-sections,-s,-z,separate-loadable-segments"
clang -std=c11 -Oz -ffreestanding -nostdinc -fno-stack-protector -Wall -Wextra -Werror -Wno-unused-function $LINK -o build/pq pq/pq.c
