#!/bin/sh
# Asks the real host what it accepts, refuses and charges: the evidence behind spec/05. Prints findings, judges nothing.
# Needs a built hostcheck and wabt. Usage: run.sh [upload|invoke|more|val|bench|final|ops]...
# ops tries every opcode in up to 162 ways and takes several minutes, so it only runs when named.
cd "$(dirname "$0")"
out=$(mktemp -d)
for c in ${@:-upload invoke more val bench final}; do
    ( python3 neg.py "$(cd .. && pwd)" cases_$c.py > "$out/$c.txt" 2>&1 || echo "PROBE STOPPED: $c" >> "$out/$c.txt" ) &
done; wait
for c in ${@:-upload invoke more val bench final}; do echo "=== $c"; cat "$out/$c.txt"; done
rm -r "$out"
