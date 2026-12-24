#!/bin/sh
# pqsign, but it remembers what it signed before: tests ask for the same signature many times. pqsign.sh DIR KIND SEED [ACCOUNT] PAYLOAD
f=$1/$2-$(printf %.16s "$3")-$(printf %.8s "$4")-$(printf %s "$5" | cut -c1-32)
[ -s "$f" ] || { build/pqsign "$2" "$3" "$4" ${5:+"$5"} > "$f.$$" && mv "$f.$$" "$f"; }
cat "$f"
