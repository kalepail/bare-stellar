#!/bin/sh
# Runs the Linux binaries in containers, one per processor: every vector, and an address
# that has to be the same as on macOS. Needs ./build.sh linux and Apple's `container` (or set RUN="docker run").
cd "$(dirname "$0")/.."
printf '%s\n' SAAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQC5MY > build/ones; build/pq address build/ones > build/address
for arch in aarch64:arm64 x86_64:amd64; do
    a=${arch%%:*}
    ${RUN:-container run} --rm --platform linux/${arch#*:} -v "$PWD":/p:ro alpine:3.22 sh -c "
        cd /p; fail=0
        [ \$(uname -m) = $a ] || { echo 'wrong processor'; exit 1; }
        for t in selftest txvectors overlayvectors prooftest mldsatest storetest; do ./build/\$t-linux-$a > /tmp/o 2>&1 || fail=1; echo \"$a \$t: \$(tail -1 /tmp/o)\"; done
        printf '%s\n' SAAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQC5MY > /tmp/k; ./build/pq-linux-$a address /tmp/k > /tmp/o && cmp /tmp/o build/address || fail=1   # a test key: 32 times 1
        [ \$fail = 0 ] && echo '$a ok' || { echo '$a FAILED'; exit 1; }" 2>&1 | grep -v '^\[' | tee build/linux-$a.log &
done
wait
grep -q '^aarch64 ok$' build/linux-aarch64.log && grep -q '^x86_64 ok$' build/linux-x86_64.log # also fails if a container never ran
