#!/usr/bin/env python3
"""Full size report for wasm files. usage: .venv/bin/python metrics.py a.wasm [...]
Writes the smallest Brotli stream next to each input as <name>.br (decodes with `brotli -d`)."""
import sys, zlib, gzip, base64, math, lzma, subprocess
from pathlib import Path
import brotli, zopfli.zlib
def run(c, i): return subprocess.run(c, input=i, stdout=subprocess.PIPE, check=True).stdout
c2048 = lambda n: math.ceil(n * 8 / 11)
for f in sys.argv[1:]:
    b = Path(f).read_bytes()
    d = zlib.compressobj(9, zlib.DEFLATED, -15); dfl = d.compress(b) + d.flush()
    zop = zopfli.zlib.compress(b, numiterations=2000, blocksplitting=True)[2:-4]
    assert zlib.decompress(dfl, -15) == zlib.decompress(zop, -15) == b
    gz = gzip.compress(b, compresslevel=9, mtime=0)
    br = min((brotli.compress(b, quality=11, lgwin=w, mode=m) for w in range(10, 25) for m in (0, 1, 2)), key=len)
    assert brotli.decompress(br) == b and run(["brotli", "-d", "-c"], br) == b
    zs = run(["zstd", "-q", "--ultra", "-22", "--no-check", "--stream-size=%d" % len(b), "-c"], b)
    assert run(["zstd", "-dcq"], zs) == b
    xz = min(len(lzma.compress(b, lzma.FORMAT_RAW, filters=[{'id': lzma.FILTER_LZMA1, 'preset': 9 | lzma.PRESET_EXTREME, 'lc': lc, 'lp': lp, 'pb': pb, 'dict_size': 4096}]))
             for lc in range(5) for lp in range(5) for pb in range(5) if lc + lp <= 4)
    Path(f).with_suffix(".br").write_bytes(br)
    print(Path(f).name)
    for k, v in [("raw wasm", len(b)), ("raw DEFLATE zlib -9", len(dfl)), ("raw DEFLATE zopfli", len(zop)), ("gzip -9", len(gz)),
                 ("Brotli q11", len(br)), ("Zstd --ultra -22", len(zs)), ("raw LZMA1 (non-standard framing)", xz)]:
        print(f"  {k:34} {v:5} bytes  base64 {len(base64.b64encode(bytes(v))):5}  base2048 {c2048(v):4} chars")
