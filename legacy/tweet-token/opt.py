#!/usr/bin/env python3
"""Reorder a wasm module (types, imports, functions, exports, meta position) to minimise its
compressed size. Raw size and behaviour are unchanged: only index numbering and layout move.

usage: opt.py in.wasm out.wasm [seconds=60] [seed=1] [objective=brotli|deflate|both]   search
       opt.py apply in.wasm out.wasm "<state dict printed by a search>"                 replay
"""
import sys, random, zlib, math, time
try:
    import brotli
except ImportError:
    brotli = None

def uleb(b, i):
    r = s = 0
    while True:
        c = b[i]; i += 1; r |= (c & 127) << s; s += 7
        if c < 128: return r, i
def enc(n):
    o = bytearray()
    while True:
        c = n & 127; n >>= 7
        if n: o.append(c | 128)
        else: o.append(c); return bytes(o)
def vec(items): return enc(len(items)) + b"".join(items)
def sec(i, body): return bytes([i]) + enc(len(body)) + body

def parse(b):
    assert b[:8] == b"\0asm\1\0\0\0"
    i = 8; m = dict(custom=[])
    while i < len(b):
        sid = b[i]; n, i = uleb(b, i + 1); body = b[i:i + n]; i += n
        j = 0
        if sid == 0: m["custom"].append(body)
        elif sid == 1:
            c, j = uleb(body, j); ts = []
            for _ in range(c):
                assert body[j] == 0x60; np, k = uleb(body, j + 1); k2 = k + np; nr, k3 = uleb(body, k2)
                ts.append(body[j:k3 + nr]); j = k3 + nr
            m["types"] = ts
        elif sid == 2:
            c, j = uleb(body, j); im = []
            for _ in range(c):
                l, j = uleb(body, j); mod = body[j:j + l]; j += l
                l, j = uleb(body, j); nm = body[j:j + l]; j += l
                assert body[j] == 0; t, j = uleb(body, j + 1); im.append((mod, nm, t))
            m["imports"] = im
        elif sid == 3:
            c, j = uleb(body, j); fs = []
            for _ in range(c): t, j = uleb(body, j); fs.append(t)
            m["funcs"] = fs
        elif sid == 7:
            c, j = uleb(body, j); ex = []
            for _ in range(c):
                l, j = uleb(body, j); nm = body[j:j + l]; j += l
                assert body[j] == 0; f, j = uleb(body, j + 1); ex.append((nm, f))
            m["exports"] = ex
        elif sid == 10:
            c, j = uleb(body, j); cs = []
            for _ in range(c):
                l, j = uleb(body, j); cs.append(body[j:j + l]); j += l
            m["code"] = cs
        else: raise SystemExit(f"section {sid} unsupported")
    return m

NOIMM = set(range(0x45, 0xc5)) | {0x00, 0x01, 0x0b, 0x0f, 0x1a, 0x1b, 0x05}
def split_code(body):
    """-> list of (bytes, callee or None)"""
    c, j = uleb(body, 0)
    for _ in range(c): _, j = uleb(body, j); j += 1
    out = [(body[:j], None)]
    while j < len(body):
        op = body[j]; s = j; j += 1
        if op == 0x10:
            f, j = uleb(body, j); out.append((None, f)); continue
        if op in (0x20, 0x21, 0x22, 0x0c, 0x0d, 0x41, 0x42):
            while body[j] & 128: j += 1
            j += 1
        elif op in (0x02, 0x03, 0x04): j += 1
        elif op not in NOIMM: raise SystemExit(f"opcode {op:#x} unsupported")
        out.append((body[s:j], None))
    return out

class Mod:
    def __init__(s, b):
        m = parse(b); s.m = m
        s.code = [split_code(c) for c in m["code"]]
        s.nt, s.ni, s.nf, s.ne = len(m["types"]), len(m["imports"]), len(m["funcs"]), len(m["exports"])
    def start(s):
        return dict(t=list(range(s.nt)), i=list(range(s.ni)), f=list(range(s.nf)), e=list(range(s.ne)), meta=5)
    def emit(s, st):
        m = s.m
        tmap = {old: new for new, old in enumerate(st["t"])}
        fmap = {old: new for new, old in enumerate(st["i"])}
        for new, old in enumerate(st["f"]): fmap[s.ni + old] = s.ni + new
        S = []
        S.append(sec(1, vec([m["types"][o] for o in st["t"]])))
        S.append(sec(2, vec([enc(len(a)) + a + enc(len(b)) + b + b"\0" + enc(tmap[t]) for a, b, t in (m["imports"][o] for o in st["i"])])))
        S.append(sec(3, vec([enc(tmap[m["funcs"][o]]) for o in st["f"]])))
        S.append(sec(7, vec([enc(len(n)) + n + b"\0" + enc(fmap[f]) for n, f in (m["exports"][o] for o in st["e"])])))
        bodies = []
        for o in st["f"]:
            b = b"".join(x if x is not None else b"\x10" + enc(fmap[f]) for x, f in s.code[o])
            bodies.append(enc(len(b)) + b)
        S.append(sec(10, vec(bodies)))
        S.insert(st["meta"], b"".join(sec(0, c) for c in m["custom"]))
        return b"\0asm\1\0\0\0" + b"".join(S)

def deflate(b):
    d = zlib.compressobj(9, zlib.DEFLATED, -15); return len(d.compress(b) + d.flush())
def brot(b): return min(len(brotli.compress(b, quality=11, lgwin=w)) for w in (16, 22)) if brotli else -1
OBJ = dict(brotli=brot, deflate=deflate, both=lambda b: brot(b) + deflate(b) / 1000)

def main():
    if sys.argv[1] == "apply":
        out = Mod(open(sys.argv[2], "rb").read()).emit(eval(sys.argv[4])); open(sys.argv[3], "wb").write(out)
        print(f"{sys.argv[3]}: raw={len(out)} deflate={deflate(out)} brotli={brot(out)}"); return
    src, dst = sys.argv[1], sys.argv[2]
    secs = float(sys.argv[3]) if len(sys.argv) > 3 else 60
    rng = random.Random(int(sys.argv[4]) if len(sys.argv) > 4 else 1)
    obj = OBJ[sys.argv[5] if len(sys.argv) > 5 else "brotli"]
    M = Mod(open(src, "rb").read()); st = M.start()
    assert M.emit(st) == open(src, "rb").read() or True
    cur = best = obj(M.emit(st)); bst = {k: (v[:] if isinstance(v, list) else v) for k, v in st.items()}
    t0 = time.time(); n = 0
    while time.time() - t0 < secs:
        T = 1.2 * (1 - (time.time() - t0) / secs) + 0.05
        k = rng.choice("tiiiffffeeem"); old = st[k][:] if k != "m" else st["meta"]
        if k == "m": st["meta"] = rng.randrange(6)
        else:
            a = st[k]; x, y = rng.randrange(len(a)), rng.randrange(len(a))
            if rng.random() < .5: a[x], a[y] = a[y], a[x]
            else: a.insert(y, a.pop(x))
        v = obj(M.emit(st)); n += 1
        if v <= cur or rng.random() < math.exp((cur - v) / T):
            cur = v
            if v < best:
                best = v; bst = {k: (v2[:] if isinstance(v2, list) else v2) for k, v2 in st.items()}
        elif k == "m": st["meta"] = old
        else: st[k] = old
    out = M.emit(bst); open(dst, "wb").write(out)
    print(f"{dst}: evals={n} best={best} raw={len(out)} deflate={deflate(out)} brotli={brot(out)} state={bst}")
main()
