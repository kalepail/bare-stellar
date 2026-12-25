#!/bin/sh
# Cuts the page's fonts down to the letters it uses. Needs curl and uv.
# Run it again when the page gets a new sign or the contract's text changes. Until then a missing one shows in the reader's own font.
set -e
cd "$(dirname "$0")"
t=$(mktemp -d); trap 'rm -r "$t"' EXIT
ft() { uvx -q --from 'fonttools[woff]' fonttools "$@"; }
ofl=https://raw.githubusercontent.com/google/fonts/main/ofl
curl -sfg -o "$t/body.ttf" "$ofl/bricolagegrotesque/BricolageGrotesque%5Bopsz,wdth,wght%5D.ttf"
curl -sf -o "$t/display.ttf" "$ofl/delagothicone/DelaGothicOne-Regular.ttf"
for w in 400:Regular 500:Medium 600:SemiBold; do curl -sf -o "$t/mono-${w%:*}.ttf" "$ofl/ibmplexmono/IBMPlexMono-${w#*:}.ttf"; done
ft varLib.instancer -q -o "$t/body-w.ttf" "$t/body.ttf" wdth=100 wght=400:800
mv "$t/body-w.ttf" "$t/body.ttf"
cat public/index.html public/*.js public/contracts/token.wat > "$t/page.txt"
for f in body display mono-400 mono-500 mono-600; do
  text="$t/page.txt"
  if [ $f = mono-400 ]; then text="$t/all.txt"; cat "$t/page.txt" public/contracts/tweet.txt > "$text"; fi
  # The licence keeps the name Plex for unchanged fonts, so the names go.
  ft subset "$t/$f.ttf" --unicodes=20-7E,A0 --text-file="$text" --layout-features+=tnum --obfuscate-names --flavor=woff2 --output-file="public/$f.woff2"
done
ls -l public/*.woff2
