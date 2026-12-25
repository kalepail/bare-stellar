#!/bin/sh
# Builds pq, the client, and the tests. -nostdinc makes "imports nothing" a compile error rather than a promise.
set -eu
cd "$(dirname "$0")"
pq/build.sh
FLAGS="-std=c11 -O2 -ffreestanding -nostdinc -fno-stack-protector -Wall -Wextra -Werror -Wno-unused-function"
TESTS="selftest txvectors overlayvectors prooftest mldsatest storetest"
[ "$(uname)" = Darwin ] && LINK="-Wl,-dead_strip" || LINK="-static -nostdlib -fuse-ld=lld -Wl,--gc-sections,-z,separate-loadable-segments" # as in pq/build.sh
for t in $TESTS; do clang $FLAGS $LINK -o build/$t tests/$t.c; done

# ./build.sh linux: static binaries for both processors, no libc. Needs LLVM's lld. tests/linux.sh runs them.
[ "${1:-}" = linux ] || exit 0
LLD=${LLD:-$(command -v ld.lld)}
for arch in x86_64 aarch64; do
    for f in pq/pq.c $(printf 'tests/%s.c ' $TESTS); do
        # Every segment on its own page: some x86-64 loaders crash on a zero-filled segment that starts mid-page.
        clang --target=$arch-linux-gnu $FLAGS -static -nostdlib --ld-path="$LLD" -Wl,--gc-sections -Wl,-z,separate-loadable-segments \
            -o build/$(basename $f .c)-linux-$arch $f &
        ALL="${ALL:-} $!"
    done
done
for one in $ALL; do wait $one; done
