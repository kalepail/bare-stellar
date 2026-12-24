"""Lossless binary transport for a subset of Soroban Wasm. Python 3.9+.
No app logic, fixture, app import list, or token vocabulary. P30 uses the host ABI.
Decode from only the packed input. The result still needs normal validation.
"""

from pathlib import Path
import sys, string, struct, io
from collections import Counter

HEADER = b"\0asm\1\0\0\0"
FIELDS = "_" + string.digits + string.ascii_lowercase + string.ascii_uppercase
LETTERS = "_" + string.ascii_lowercase
SYMS = "_" + string.digits + string.ascii_uppercase + string.ascii_lowercase
# Soroban v30 env.json module order and argument counts (all i64 -> i64).
ENV30 = "x4220001000 i1111211211411111141111112222222222222222111122222222 m03221222113434 v0322121211132322223 l322231114232133455152 d33 b11442032212111323442211311 c1313312221212221222222122288222221111444 a211111111101 t00 p1121"
HOST30 = [(m[0], FIELDS[i], int(n)) for m in ENV30.split() for i, n in enumerate(m[1:])]


def symbol(s):
    n = 0
    for c in s:
        n = n * 64 + 1 + SYMS.index(c)
    return n * 256 + 14


def leb(n, signed=False):
    a = bytearray()
    while True:
        v = n & 127
        n >>= 7
        if (n == 0 and (not signed or v < 64)) or (signed and n == -1 and v >= 64):
            return bytes(a) + bytes([v])
        a.append(v | 128)


def series(x):
    return leb(len(x)) + b"".join(x)


def section(i, b):
    return bytes([i]) + leb(len(b)) + b


def meta(v):
    return section(0, b"\x11contractenvmetav0" + struct.pack(">III", 0, v, 0))


def sig(n, t):
    return b"\x60" + leb(n) + b"\x7e" * n + bytes([1, 126 + t])


def bits(n):
    return max(0, n - 1).bit_length()


def readleb(read, signed=False):
    val = shift = 0
    while shift < 70:
        x = read(8)
        val |= (x & 127) << shift
        shift += 7
        if x < 128:
            return val - (1 << shift if signed and x & 64 else 0)
    raise ValueError("bad LEB")


class File(io.BytesIO):
    def u8(self, n=8):
        assert n == 8
        return self.read(1)[0]

    def num(self, signed=False):
        return readleb(self.u8, signed)

    def block(self):
        return self.read(self.num())

    def many(self):
        return range(self.num())

    def check(self, b):
        assert self.read(len(b)) == b


def unpack(data):
    stream = "".join(format(c, "08b") for c in data)
    pos = 0

    def take(n):
        nonlocal pos
        pos += n
        if pos > len(stream):
            raise ValueError("truncated bitstream")
        return int(stream[pos - n : pos] or "0", 2)

    types = []

    def typecode(n, t=0):
        b = sig(n, t)
        if b not in types:
            types.append(b)
        return leb(types.index(b))

    def index(n):
        k = bits(n)
        cut = (1 << k) - n
        if not k:
            return 0
        x = take(k - 1)
        return x if x < cut else x * 2 + take(1) - cut

    v = take(6)
    memory = None
    if v >= 30 and take(1):
        memory = bytes(take(8) for _ in range(take(8)))
    imports = []
    for _ in range(take(5)):
        if v >= 30:
            mod, field, arity = HOST30[take(8)]
        else:
            mod, field, arity = LETTERS[take(5)], FIELDS[take(6)], take(3)
        imports.append(
            b"\1" + mod.encode() + b"\1" + field.encode() + b"\0" + typecode(arity)
        )
    count = take(5)
    nf = len(imports) + count
    exports = []
    funcs = []
    localsizes = []
    symbols = []
    for ix in range(count):
        n = take(3)
        t = take(1)
        funcs.append(typecode(n, t))
        l = take(3) + 1 if take(1) else 0
        localsizes.append((n, l))
        while take(1):
            s = (
                "__constructor"
                if v >= 30 and take(1)
                else "".join(LETTERS[take(5)] for _ in range(take(4) + 1))
            )
            exports.append(leb(len(s)) + s.encode() + b"\0" + leb(len(imports) + ix))
            if len(s) <= 9:
                symbols.append(symbol(s))
    bodies = []
    for n, l in localsizes:
        b = bytearray(bytes([1, l, 126]) if l else b"\0")
        depth = 1
        while depth:
            if take(1):
                b += b"\x10" + leb(index(nf))
            elif not take(1):
                b += b"\x20" + leb(index(n + l))
            else:
                k = take(3)
                if k == 0:
                    depth -= 1
                    b.append(11)
                elif k == 1:
                    b.append(26)
                elif k == 2:
                    b += b"\x22" + leb(index(n + l))
                elif k == 3:
                    depth += 1
                    b += bytes([4, [64, 126][take(1)]])
                elif k == 4:
                    c = take(4)
                    if c == 15:
                        c = readleb(take, True)
                    elif c == 14:
                        c = symbols[take(bits(len(symbols)))]
                    elif c == 13:
                        c = readleb(take, True) * 2**32 + 4
                    else:
                        c -= 1
                    b += b"\x42" + leb(c, True)
                elif k == 5:
                    b.append(15)
                elif k == 6:
                    x = take(8)
                    if x in (33, 35, 36, 12, 13):
                        b += bytes([x]) + leb(readleb(take))
                    elif x == 65:
                        b += b"\x41" + leb(readleb(take, True), True)
                    elif x in (0, 1, 27) or 69 <= x <= 196:
                        b.append(x)
                    else:
                        raise ValueError("unsupported opcode")
                else:
                    b.append(5)
        bodies.append(leb(len(b)) + b)
    if len(stream) - pos > 7 or "1" in stream[pos:]:
        raise ValueError("trailing bits")
    mem = []
    data = []
    if memory is not None:
        exports.append(b"\x06memory\x02\x00")
        mem.append(b"\x00\x01")
        data.append(b"\x00\x41\x00\x0b" + leb(len(memory)) + memory)
    return (
        HEADER
        + b"".join(
            section(i, series(rows))
            for i, rows in [
                (1, types),
                (2, imports),
                (3, funcs),
                (5, mem),
                (7, exports),
                (10, bodies),
                (11, data),
            ]
            if rows
        )
        + meta(v)
    )


def pack(wasm):
    f = File(wasm)
    f.check(HEADER)
    sections = {}
    while f.tell() < len(wasm):
        i = f.u8()
        sections[i] = File(f.block())
    chunks = []
    cost = Counter()

    def put(v, w, group):
        assert 0 <= v < 1 << w
        cost[group] += w
        if w:
            chunks.append(format(v, "0%db" % w))

    def index(i, n, group):
        k = bits(n)
        cut = (1 << k) - n
        if k == 0:
            assert i == 0
            return
        if i < cut:
            put(i, k - 1, group)
        else:
            put(i + cut, k, group)

    def write(b, group):
        for x in b:
            put(x, 8, group)

    v = sections[0].getvalue()[-5]
    put(v, 6, "header")
    if v >= 30:
        put(int(5 in sections), 1, "header")
        if 5 in sections:
            data = sections[11]
            data.check(b"\1\0\x41\0\x0b")
            seg = data.block()
            put(len(seg), 8, "memory")
            write(seg, "memory")
    f = sections[1]
    types = []
    for _ in f.many():
        f.check(b"\x60")
        n = f.num()
        f.check(b"\x7e" * n + b"\x01")
        types.append((n, f.u8() - 126))
    f = sections.get(2, File(b"\0"))
    ni = f.num()
    put(ni, 5, "header")
    for _ in range(ni):
        mod = f.block().decode()
        field = f.block().decode()
        f.check(b"\0")
        n, t = types[f.num()]
        assert t == 0
        if v >= 30:
            put(HOST30.index((mod, field, n)), 8, "imports")
        else:
            put(LETTERS.index(mod), 5, "imports")
            put(FIELDS.index(field), 6, "imports")
            put(n, 3, "imports")
    f = sections.get(7, File(b"\0"))
    exports = {}
    for _ in f.many():
        s = f.block().decode()
        if f.u8() == 2:
            f.u8()
            continue
        exports.setdefault(f.num(), []).append(s)
    f = sections[3]
    nf = f.num()
    put(nf, 5, "header")
    g = sections[10]
    assert g.num() == nf
    todo = []
    symbols = []
    for i in range(nf):
        n, t = types[f.num()]
        put(n, 3, "types")
        put(t, 1, "types")
        a = File(g.block())
        ng = a.num()
        put(ng, 1, "types")
        l = 0
        if ng:
            l = a.num()
            a.check(b"\x7e")
            put(l - 1, 3, "types")
        todo.append((n + l, a))
        for s in exports.get(ni + i, []):
            put(1, 1, "exports")
            if v >= 30:
                put(int(s == "__constructor"), 1, "exports")
                if s == "__constructor":
                    continue
            put(len(s) - 1, 4, "exports")
            for c in s:
                put(LETTERS.index(c), 5, "exports")
            if len(s) <= 9:
                symbols.append(symbol(s))
        put(0, 1, "exports")
    nf += ni
    for nl, a in todo:
        while a.tell() < len(a.getvalue()):
            op = a.u8()
            if op == 16:
                put(1, 1, "call")
                index(a.num(), nf, "call")
            elif op == 32:
                put(0, 2, "get")
                index(a.num(), nl, "get")
            else:
                k = {11: 0, 26: 1, 34: 2, 4: 3, 66: 4, 15: 5, 5: 7}.get(op, 6)
                group = [
                    "end",
                    "drop",
                    "tee",
                    "if",
                    "const",
                    "return",
                    "other",
                    "else",
                ][k]
                put(8 + k, 5, group)
                if k == 2:
                    index(a.num(), nl, group)
                if k == 3:
                    put([64, 126].index(a.u8()), 1, group)
                if k == 4:
                    c = a.num(True)
                    if -1 <= c <= 11:
                        put(c + 1, 4, group)
                    elif c & 0xFFFFFFFF == 4:
                        put(13, 4, group)
                        write(leb(c >> 32, True), group)
                    elif c in symbols:
                        put(14, 4, group)
                        put(symbols.index(c), bits(len(symbols)), group)
                    else:
                        put(15, 4, group)
                        write(leb(c, True), group)
                if k == 6:
                    put(op, 8, group)
                    if op in (33, 35, 36, 12, 13, 65):
                        write(leb(a.num(op == 65), op == 65), group)
    s = "".join(chunks)
    print(len(s), "bits", dict(cost))
    s += "0" * (-len(s) % 8)
    out = int(s, 2).to_bytes(len(s) // 8, "big")
    assert unpack(out) == wasm
    return out


if __name__ == "__main__":
    action, src, dst = sys.argv[1:]
    Path(dst).write_bytes(
        {"pack": pack, "unpack": unpack}[action](Path(src).read_bytes())
    )
