#!/usr/bin/env python3
"""wat -> wasm with the Soroban meta section. usage: b.py x.wat [proto]"""
import sys, subprocess, struct
from pathlib import Path
p = Path(sys.argv[1]); proto = int(sys.argv[2]) if len(sys.argv) > 2 else 0
tmp = p.with_suffix(".tmp.wasm")
subprocess.run(["wat2wasm", str(p), "-o", str(tmp)], check=True)
b = tmp.read_bytes(); tmp.unlink()
body = b"\x11contractenvmetav0" + struct.pack(">III", 0, proto, 0)
out = b + bytes([0, len(body)]) + body
p.with_suffix(".wasm").write_bytes(out)
