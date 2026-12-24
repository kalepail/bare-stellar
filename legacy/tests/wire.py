#!/usr/bin/env python3
"""The wire language and the smallest contracts, in the real protocol 30 host (tests/hostcheck). Test only.
Two compilers exist, one in C and one in wire itself, and they must agree on every byte."""
import glob, hashlib, os, random, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BAREC, HOST = f"{ROOT}/build/barec", f"{ROOT}/tests/hostcheck/target/release/hostcheck"
tmp = tempfile.mkdtemp()
failures = []
def check(ok, what, detail=""):
    if not ok: failures.append(f"{what}\n{detail}")
    return ok

def compile_c(name, src):
    path = f"{tmp}/{name}"
    open(path + ".wire", "w").write(src)
    r = subprocess.run([BAREC, path + ".wire", path + ".wasm"], capture_output=True, text=True, timeout=10)
    return (open(path + ".wasm", "rb").read() if r.returncode == 0 else None), r.stdout + r.stderr
def host(wasm, *args):
    r = subprocess.run([HOST, wasm, *args], capture_output=True, text=True, timeout=50)
    text = r.stdout + r.stderr
    return [m == "ok" for m in re.findall(r"(?m)^invoke .*?: (ok|FAILED) ", text)], text
def compile_wire(src):
    got, text = host(f"{ROOT}/build/wire.wasm", "compile", "hex:" + src.encode().hex())
    m = re.search(r"(?m)^invoke .*?: ok Bytes\(([0-9a-f]*)\)", text)
    return bytes.fromhex(m.group(1)) if m else None, text

META = "001e11" + b"contractenvmetav0".hex() + "000000000000001e00000000"
SOURCE = {n: open(f"{ROOT}/lang/wire/{n}.wire").read() for n in ("setup", "pq", "hash", "maker", "wire")}
SOURCE |= {os.path.basename(f)[:-5]: open(f).read() for f in glob.glob(f"{ROOT}/lang/wire/*/*.wire")}
BYTES = {  # worked out by hand before the language existed
    "once": "0061736d01000000" "0108" "0160037e7e7e017e" "0207" "010164015f0000" "0711" "010d" + b"__constructor".hex() + "0000" + META,
    "purse": "0061736d01000000" "0117" "0360037e7e7e017e60027e7e017e60057e7e7e7e7e017e" "0213" "030164015f0000016c0161000101760134000103020102" "0704" "0100000" "3" "0a18" "0116" "00" "2002200320042000100220002001100110021000" "0b" + META,
    "wallet": "0061736d01000000" "011c" "0460017e017e60037e7e7e017e60027e7e017e60057e7e7e7e7e017e" "0219" "040161013000000164015f0001016c0161000201760134" "0002" "03020103" "0704" "01000004" "0a19" "0117" "00" "200010001a20022003200420002001100210031001" "0b" + META,
    "owned": "0061736d01000000" "010e" "0260037e7e7e017e60027e7e017e" "0219" "040164015f0000016c015f0000016c013100010161015f0001" "03020100" "0714" "020d" + b"__constructor".hex() + "0001000004" "0a14" "0112" "00" "20002000200120021000100220021003" "0b" + META,
}
TYPES = "0260027e7e017e60037e7e7e017e"
BYTES |= {
    "small": "0061736d01000000" "010e" + TYPES + "020d" "02016c013100000161015f0000" "03020101" "0710" "010c" + b"__check_auth".hex() + "0002" "0a0e" "010c" "00" "42024202100020021001" "0b" + META,
    "setup": "0061736d01000000" "010d" "0260037e7e7e017e60017e017e" "020d" "02016c015f0000016c01360001" "03020100" "0711" "010d" + b"__constructor".hex() + "0002" "0a11" "010f" "00" "2002200120021000" "1a" "20001001" "0b" + META,
    "account": "0061736d01000000" "010e" "0260037e7e7e017e60027e7e017e" "0213" "03016c015f0000016c013100010161015f0001" "03020100" "0720" "020d" + b"__constructor".hex() + "0000" "0c" + b"__check_auth".hex() + "0003" "0a0e" "010c" "00" "42024202100120021002" "0b" + META,
}
def in_client(name):
    """The bytes the client uploads are the ones the source compiles to."""
    text = re.search(r"(?s)static const u8 " + name.upper() + r"\[(\d+)\] = \{(.*?)\n\};", open(f"{ROOT}/src/pq.c").read())
    items = re.findall(r"'.'|0x[0-9a-f]+|\d+", re.sub(r"//.*", "", text.group(2)))
    got = bytes(ord(i[1]) if i[0] == "'" else int(i, 0) for i in items)
    check(got == compile_c(name + "-again", SOURCE[name])[0] and len(got) == int(text.group(1)), f"{name} in src/pq.c is not what its source compiles to", got.hex())
def exact(name):
    got, out = compile_c(name, SOURCE[name])
    if not check(got is not None, f"{name} does not compile", out): return
    if name in TESTED: check(hashlib.sha256(got).hexdigest() == TESTED[name], f"{name} is not what was tested before bare stopped signing for it", got.hex())
    if name in BYTES: check(got.hex() == BYTES[name], f"{name} is not the expected bytes", got.hex() + "\n" + BYTES[name])
    twin, text = compile_wire(SOURCE[name])
    check(twin == got, f"the two compilers disagree about {name}", text[-600:])

TESTED = {"lattice": "3574461505bf5883f1b262655f5772c9a80587a6435a45652f2cd161d1cc41c4", "lattice-only": "8d9b34a9caa489f4fadf99227c014785ab56b4826e4c026075673cac8031dd2a"}
ZERO, OTHER = "hex:" + "00" * 32, "hex:" + "11" * 32
def pay(who, frm, to, n=1000): return f"{who} transfer_from {frm} self {to} i128:{n}"
OWNED, WALLET, PURSE, ONCE = ("--ctor", "xlm,source,void"), (), (), ("--ctor", "xlm,sym:transfer,[self,acct:8,i128:1000]")
def owned(who, fn="transfer", args="[self,acct:8,i128:1000]", token="xlm"): return [*who, "", token, "sym:" + fn, args]
def wallet(who, args="[acct:8,i128:1000]", owner="acct:7", salt=ZERO, fn="transfer", token="xlm"): return [*who, "", owner, salt, token, "sym:" + fn, args]
def purse(who, args, owner="acct:7", salt=ZERO, fn="approve", token="xlm"): return [*who, "", owner, salt, token, "sym:" + fn, args]
def spend(who, spender, to, n=1000): return [*who, "xlm.transfer_from", spender, "self", to, f"i128:{n}"]
def ask(who, to="acct:8", n=1000): return [*who, "spend", to, f"i128:{n}"]            # through the wallet's own __check_auth
def signed(*call): return ["permit", *call]                                          # a permission the owner signed, which others can carry
ACCOUNT, SMALL = ("--ctor", "void,source,void"), ("--also", f"{tmp}/small.wasm", "--ctor", f"code:{tmp}/small.wasm,source,void")
ME, THEM, YES, NO = [], ["@9"], True, False   # account 7 made the contract; account 9 is a stranger
APPROVE = purse(ME, "[i128:3000,1000]")
SIGNED = signed("spend", "acct:8", "i128:1000")
def both(what, calls): return [("account", ACCOUNT, what, calls), ("setup", SMALL, what, calls)]
ATTACKS = [  # contract, how it is made, what it is about, [(call, whether it must work)]
    ("wallet", WALLET, "the owner pays", [(wallet(ME), YES), (wallet(ME, "[contract:5,i128:1000]"), YES), (wallet(ME, "[acct:8,i128:9999]"), NO)]),
    ("wallet", WALLET, "a stranger names the owner", [(wallet(THEM, "[acct:9,i128:1000]"), NO)]),
    ("wallet", WALLET, "a stranger names themself", [(wallet(THEM, "[acct:9,i128:1000]", owner="acct:9"), NO)]),
    ("wallet", WALLET, "a stranger repeats the owner's call", [(wallet(ME), YES), (wallet(THEM), NO)]),
    ("wallet", WALLET, "another salt", [(wallet(ME, salt=OTHER), NO)]),
    ("wallet", WALLET, "a stranger takes it directly", [(["@9", "xlm.transfer", "self", "acct:9", "i128:1000"], NO)]),
    ("wallet", WALLET, "a stranger cannot even do what a purse allows", [(wallet(THEM, "[i128:1000]", fn="burn"), NO), (wallet(THEM, "[acct:9,i128:1000,1000]", fn="approve"), NO), (wallet(THEM, "[acct:7,i128:1000]"), NO)]),
    ("wallet", WALLET, "a contract as the owner, which has not agreed", [(wallet(THEM, "[acct:9,i128:1000]", owner="self"), NO), (wallet(THEM, "[acct:9,i128:1000]", owner="xlm"), NO)]),
    ("wallet", WALLET, "calling back into itself", [(wallet(ME, "[acct:9,i128:1]", token="self"), NO)]),
    ("wallet", WALLET, "a negative amount", [(wallet(ME, "[acct:8,i128:-5]"), NO)]),
    ("wallet", WALLET, "an owner can approve others", [(wallet(ME, "[acct:9,i128:500,1000]", fn="approve"), YES), (spend(THEM, "acct:9", "acct:9", 500), YES), (spend(THEM, "acct:9", "acct:9", 1), NO)]),
    ("owned", OWNED, "the owner pays", [(owned(ME), YES), (owned(ME, args="[self,contract:5,i128:1000]"), YES), (owned(ME, args="[self,acct:8,i128:9999]"), NO)]),
    ("owned", OWNED, "a stranger pays themself", [(owned(THEM, args="[self,acct:9,i128:1000]"), NO)]),
    ("owned", OWNED, "a stranger repeats the owner's call", [(owned(ME), YES), (owned(THEM), NO)]),
    ("owned", OWNED, "setting a new owner", [(["@9", "__constructor", "xlm", "acct:9", "void"], NO)]),
    ("owned", OWNED, "a stranger takes it directly", [(["@9", "xlm.transfer", "self", "acct:9", "i128:1000"], NO)]),
    ("owned", OWNED, "a stranger approves themself", [(owned(THEM, "approve", "[self,acct:9,i128:1000,1000]"), NO)]),
    ("owned", OWNED, "a function that returns true", [(owned(THEM, "authorized", "[acct:9]"), NO)]),
    ("owned", OWNED, "a function that returns an amount", [(owned(THEM, "balance", "[self]"), NO)]),
    ("owned", OWNED, "burning", [(owned(ME, "burn_from", "[self,acct:8,i128:1000]"), NO), ]),
    ("owned", OWNED, "calling back into itself", [(owned(THEM, "transfer", "[self,acct:9,i128:1]", token="self"), NO)]),
    ("owned", OWNED, "an account as the token", [(owned(THEM, token="acct:9"), NO)]),
    ("owned", OWNED, "a negative amount", [(owned(ME, args="[self,acct:8,i128:-5]"), NO)]),
    ("once", ONCE, "running it again", [(["__constructor", "xlm", "sym:transfer", "[self,acct:8,i128:1000]"], NO)]),
    ("once", ONCE, "a stranger takes what is left", [(["@9", "xlm.transfer", "self", "acct:9", "i128:1000"], NO)]),
    ("once", ONCE, "its maker takes what is left, which is lost", [(["xlm.transfer", "self", "acct:7", "i128:1000"], NO)]),
    ("once", ("--ctor", "xlm,sym:approve,[self,source,i128:3000,1000]"), "with an allowance it pays repeatedly", [
        (spend(ME, "acct:7", "acct:8"), YES), (spend(ME, "acct:7", "contract:5"), YES), (spend(ME, "acct:7", "acct:8", 1001), NO)]),
    ("once", ("--ctor", "xlm,sym:approve,[self,source,i128:3000,1000]"), "which a stranger cannot use", [(spend(THEM, "acct:9", "acct:9"), NO)]),
    ("purse", PURSE, "the maker approves and pays", [(APPROVE, YES), (spend(ME, "acct:7", "acct:8"), YES), (spend(ME, "acct:7", "contract:5"), YES), (spend(ME, "acct:7", "acct:8", 1001), NO)]),
    ("purse", PURSE, "a stranger says they made it", [(purse(THEM, "[i128:3000,1000]", owner="acct:9"), NO)]),
    ("purse", PURSE, "another salt", [(purse(THEM, "[i128:3000,1000]", salt=OTHER), NO)]),
    ("purse", PURSE, "a stranger spends the maker's allowance", [(APPROVE, YES), (spend(THEM, "acct:7", "acct:9"), NO)]),
    ("purse", PURSE, "a stranger spends as themself", [(APPROVE, YES), (spend(THEM, "acct:9", "acct:9"), NO)]),
    ("purse", PURSE, "a stranger adds a receiver", [(purse(THEM, "[acct:9,i128:1000]", fn="transfer"), NO)]),
    ("purse", PURSE, "burning", [(purse(THEM, "[]", fn="burn"), NO)]),
    ("purse", PURSE, "a stranger spends the maker's own XLM", [(purse(THEM, "[acct:9,i128:1000]", fn="transfer_from"), NO)]),
    # What a stranger can do to a purse. None of it earns them anything, but it is why a purse is not the default.
    ("purse", PURSE, "known: a stranger sends it back to its maker", [(purse(THEM, "[i128:1000]", fn="transfer"), YES)]),
    ("purse", PURSE, "known: a stranger cancels the allowance", [(APPROVE, YES), (purse(THEM, "[i128:0,0]"), YES), (spend(ME, "acct:7", "acct:8"), NO), (APPROVE, YES), (spend(ME, "acct:7", "acct:8"), YES)]),
    ("purse", PURSE, "known: never approve a purse as a spender", [(["xlm.approve", "acct:7", "self", "i128:1000", "1000"], YES), (purse(THEM, "[acct:9,i128:1000]", fn="transfer_from"), YES)]),
]
ATTACKS += [c for what, calls in [
    ("the owner pays", [(ask(ME), YES), (ask(ME, "contract:5"), YES), (ask(ME, n=9999), NO)]),
    ("a stranger pays", [(ask(THEM, "acct:9"), NO), (ask(THEM), NO)]),
    ("a stranger repeats the owner's payment", [(ask(ME), YES), (ask(THEM), NO)]),
    ("a stranger takes it directly", [(["@9", "xlm.transfer", "self", "acct:9", "i128:1000"], NO), (["@9", "xlm.approve", "self", "acct:9", "i128:1000", "1000"], NO)]),
    ("a stranger calls what only the host may", [(["@9", "__constructor", "void", "acct:9", "void"], NO), (["@9", "__check_auth", "hex:00", "void", "[]"], NO), (["@9", "", "void"], NO)]),
    ("a negative amount", [(ask(ME, n=-5), NO)]),
    ("a signed payment, carried by a stranger, once", [(SIGNED, None), (ask(THEM), YES), (ask(THEM), NO)]),
    ("a signed payment with another receiver", [(SIGNED, None), (ask(THEM, "acct:9"), NO)]),
    ("a signed payment with another amount", [(SIGNED, None), (ask(THEM, n=1001), NO)]),
    ("a permission for something else", [(signed("", "acct:8", "i128:1000"), None), (ask(THEM), NO)]),
] for c in both(what, calls)] + [
    ("setup", ("--also", f"{tmp}/small.wasm", "--ctor", f"code:{tmp}/small.wasm,acct:8,void"), "somebody else as the owner", [(ask(ME), NO), (["@8", "spend", "acct:9", "i128:1000"], YES)]),
    ("setup", SMALL, "a stranger turns it into something else", [(["@9", "__constructor", f"code:{tmp}/setup.wasm", "acct:9", "void"], NO)]),
    # A permission signed for the 134-byte wallet covers everything. One for `owned` leaves out the function's name.
    ("wallet", WALLET, "a signed payment, carried by a stranger, once", [(signed(*wallet(ME)), None), (wallet(THEM), YES), (wallet(THEM), NO)]),
    ("wallet", WALLET, "a signed payment with another receiver", [(signed(*wallet(ME)), None), (wallet(THEM, "[acct:9,i128:1000]"), NO)]),
    ("wallet", WALLET, "a signed payment with another function", [(signed(*wallet(ME)), None), (wallet(THEM, fn="burn_from"), NO)]),
    ("wallet", WALLET, "a signed payment with another token", [(signed(*wallet(ME)), None), (wallet(THEM, token="contract:5"), NO)]),
    ("owned", OWNED, "a signed payment, carried by a stranger, once", [(signed("", "self", "acct:8", "i128:1000"), None), (owned(THEM), YES), (owned(THEM), NO)]),
    ("owned", OWNED, "a signed payment with another receiver", [(signed("", "self", "acct:8", "i128:1000"), None), (owned(THEM, args="[self,acct:9,i128:1000]"), NO)]),
    ("owned", OWNED, "a signed payment with another function", [(signed("", "self", "acct:8", "i128:1000"), None), (owned(THEM, "burn_from"), NO)]),
]
def attack(case):
    name, how, what, calls = case
    for i, (call, want) in enumerate(calls):   # each gets a run of its own, after the ones before it that worked
        if want is None: continue              # not a call, but a permission that the later ones carry
        before = [c for c, w in calls[:i] if w is not NO]
        works = [w for c, w in calls[:i] if w]
        args = ["--xlm", "5000", *how]
        for j, c in enumerate(before + [call]): args += (["--"] if j else []) + c
        got, text = host(f"{tmp}/{name}.wasm", *args)
        check("create: ok" in text and got == works + [want], f"{name}, {what}: {call} should {'work' if want else 'be refused'}", text[-900:])

U = "use f d _ 3\nuse g l 1 2\n"
REJECT = {
    "a test as a value": "test < 54 2\npub \"\" a b = < a b", "a test in parentheses as a value": "test < 54 2\npub \"\" a b = (< a b)", "a value as a test": "pub \"\" a = if a 1 2",
    "a test as an argument": U + "test < 54 2\npub \"\" a b = f a (g a b) (< a b)", "too few arguments": U + "pub \"\" a b = f a (g a b)", "too many arguments": U + "pub \"\" a b = g (f a b b) b b",
    "unknown name": "pub \"\" a = b", "missing )": "pub \"\" a = (a", "extra )": "pub \"\" a = a)", "again outside rec": "pub \"\" a = again a", "set of a parameter": "pub \"\" a = set a 1; a",
    "set of a parameter that hides a variable": "var v\ndef r = v\npub \"\" v = set v 1; r", "a constant that is a name": "let k typo\npub \"\" a = a; k",
    "unused import": "use f d _ 3\npub \"\" a = (a)", "nothing exported": "def f a = a", "a name twice": "let f 1\nlet f 2\npub \"\" a = (f)", "a parameter twice": "pub \"\" a a = (a)",
    "a symbol of 10": "pub \"\" a = ('abcdefghij)", "an empty symbol": "pub \"\" a = (')", "a large u32": "pub \"\" a = (4294967296u)", "a large number": "pub \"\" a = (9223372036854775808)",
    "odd hex": "op + 7 2\npub \"\" a = + a a", "not hex": "op + zz 2\npub \"\" a = + a a", "an export of a constant": "let x 5\npub \"\" = x", "an export of a parameterless literal": "pub \"\" = 5",
    "a missing body": "pub \"\" a =", "a missing =": "pub \"\" a", "no keyword": "hello", "exported twice": "pub \"\" a = (a)\npub \"\" b = (b)", "a dangling ;": "pub \"\" a = a;", "a long module": "use f dd _ 3\npub \"\" = f",
    "set at the end": "var v\npub \"\" a = set v a;", "an arity of 10": "use f d _ 10\npub \"\" = f", "deep nesting": "pub \"\" a = " + "(" * 300 + "a" + ")" * 300, "nothing": "",
    "memory as a value": "mem memory\npub \"\" a = (memory)", "memory as a function": "mem memory\npub \"\" a = memory a", "memory twice": "mem memory\nmem memory\npub \"\" a = (a)", "memory without a name": "mem", "set of memory": "mem memory\npub \"\" a = set memory 1; a",
}
def rejected(item):
    name, src = item
    wasm, out = compile_c("reject_" + re.sub(r"\W", "_", name), src)
    check(wasm is None and re.match(r".*:\d+: .", out) is not None, f"should be refused with a line and a reason: {name}", out[:300])

M = 2**64
OPS = {"+": ("7c", lambda a, b: a + b), "-": ("7d", lambda a, b: a - b), "*": ("7e", lambda a, b: a * b), "&": ("83", lambda a, b: a & b), "|": ("84", lambda a, b: a | b),
       "<<": ("86", lambda a, b: a << (b % 64)), ">>": ("88", lambda a, b: a >> (b % 64))}
TESTS = {"=": ("51", lambda a, b: a == b), "<": ("54", lambda a, b: a < b), ">": ("56", lambda a, b: a > b)}
HEAD = "".join(f"op {k} {h} 2\n" for k, (h, _) in OPS.items()) + "".join(f"test {k} {h} 2\n" for k, (h, _) in TESTS.items())
SYMBOL = "_0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
def symbol(s):
    v = 0
    for c in s: v = v << 6 | SYMBOL.index(c) + 1
    return v << 8 | 14
def expr(r, names, calls, depth):
    """A random expression as (text, function of the variables giving its value)."""
    if depth == 0 or r.random() < .15:
        if r.random() < .7: n = r.choice(names); return n, lambda e: e[n]
        k = r.random()
        if k < .2: s = "".join(r.choice(SYMBOL) for _ in range(r.randrange(1, 10))); return "'" + s, lambda e: symbol(s)
        v = r.choice([0, 1, 63, 64, 127, 128, 8191, 8192, r.randrange(2**16), r.randrange(2**32), r.randrange(2**62)])
        if k < .5: v = r.choice([v % 2**32, 2**31, 2**32 - 1]); return f"{v}u", lambda e: v << 32 | 4
        return str(v), lambda e: v
    sub = lambda: expr(r, names, calls, depth - 1)
    k = r.random()
    if k < .2:
        t = r.choice(list(TESTS)); a, b, c, d = sub(), sub(), sub(), sub(); f = TESTS[t][1]
        return f"if ({t} {a[0]} {b[0]}) ({c[0]}) ({d[0]})", lambda e: c[1](e) if f(a[1](e), b[1](e)) else d[1](e)
    if k < .3: a, b = sub(), sub(); return f"(set v {a[0]}; {b[0]})", lambda e: (e.__setitem__("v", a[1](e)), b[1](e))[1]
    if k < .35: a, b = sub(), sub(); return f"({a[0]}; {b[0]})", lambda e: (a[1](e), b[1](e))[1]
    if k < .5 and calls:
        name, arity, body = r.choice(calls); xs = [sub() for _ in range(arity)]
        def run(e):
            inner = dict(zip("abc", [x[1](e) for x in xs]))
            inner["v"] = e["v"]; out = body(inner); e["v"] = inner["v"]; return out
        return f"({name} " + " ".join(x[0] for x in xs) + ")", run
    o = r.choice(list(OPS)); a, b = sub(), sub(); f = OPS[o][1]
    return f"({o} {a[0]} {b[0]})", lambda e: f(a[1](e), b[1](e)) % M
def fuzz(seed):
    """Both compilers give the same bytes, and those compute what the source says."""
    r = random.Random(seed)
    calls, text = [], HEAD + "var v#right after a word\nrec count n s = if (= n 0) s (if (> n 9) 0 (if (< n 4) (set v (+ v 1); 0) 0); if (= n 0) 0 (again (- n 1) (+ s n)))\n"
    for i in range(4):
        arity = r.randrange(1, 4); names = list("abc"[:arity]) + ["v"]
        t, f = expr(r, names, calls, 4)
        text += f"def f{i} {' '.join('abc'[:arity])} = {t}   # {i}\n"; calls.append((f"f{i}", arity, f))
    if seed % 2: text = "mem memory\nop here 413d 0\nop keep 370000 3\nop load a7290000 1\n" + text      # what goes into memory comes out again, and the rest is 0
    use = ("set v (load (keep 61 here v)); set v (+ v (load 53)); set v (- v (load 53)); set v (+ v (load 72)); " if seed % 2 else "") + " ".join(f"set v (+ v ({n} {' '.join(['x', 'y', '7'][:a])}));" for n, a, _ in calls)
    text += f"pub run a b = again_ (>> a 32) (>> b 32)\ndef again_ x y = {use} | (<< (& (+ v (count (& x 15) 0)) 4294967295) 32) 4\n"
    a, b = r.randrange(2**32), r.choice([0, 1, 2**32 - 1, r.randrange(2**32)])
    v = 0
    for _, _, f in calls: v = (v + f({"a": a, "b": b, "c": 7, "v": v})) % M  # like wasm, this reads v before the call changes it
    want = (v + sum(range((a & 15) + 1))) % 2**32  # v is read before count adds to it
    wasm, out = compile_c(f"fuzz{seed}", text)
    if not check(wasm is not None, f"fuzz {seed} does not compile", out + text): return
    twin, log = compile_wire(text)
    check(twin == wasm, f"fuzz {seed}: the compilers disagree", text + log[-300:])
    got, log = host(f"{tmp}/fuzz{seed}.wasm", "run", str(a), str(b))
    check(f": ok U32({want})" in log, f"fuzz {seed}: expected {want}", text + log[-300:])

if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 150
    r = subprocess.run([BAREC, f"{ROOT}/lang/wire/wire.wire", f"{ROOT}/build/wire.wasm"], capture_output=True, text=True)
    if r.returncode: sys.exit(r.stdout + r.stderr)
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        list(pool.map(exact, SOURCE)); list(pool.map(in_client, ("pq", "hash", "maker")))
        jobs = [pool.submit(attack, c) for c in ATTACKS] + [pool.submit(rejected, i) for i in REJECT.items()] + [pool.submit(fuzz, s) for s in range(n)]
        for j in jobs: j.result()
    for f in failures[:5]: print("FAIL", f[:3000])
    print(f"{len(SOURCE)} exact, {sum(w is not None for c in ATTACKS for _, w in c[3])} calls to the smallest contracts, {len(REJECT)} refused programs, {n} random programs: " + (f"{len(failures)} FAILED" if failures else "all passed"))
    sys.exit(bool(failures))
