#!/bin/sh
# Proves the on-chain outcome of every transaction in the given logs, a few at a time. Each log holds the commands that do it.
cd "$(dirname "$0")/.."
for f in "$@"; do grep -o 'bare result .*' "$f" | sed "s|^bare result|$(basename "$f" .log)|"; done |
    xargs -P 6 -L 1 sh -c 'out=$(./build/bare result "$1" "$2" "$3" 2>&1 | tr "\n" " "); printf "%-20s %s %s\n" "$0" "$1" "$out"' | sort
