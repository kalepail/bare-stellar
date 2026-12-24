#!/usr/bin/env python3
"""Runs compiled contracts in the real protocol 30 host (tests/hostcheck) and compares with what the source means.
Test only. Three parts: fixed cases, programs that must not compile, and random arithmetic against a Python model."""
import os, random, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BAREC, HOST = f"{ROOT}/build/barec", f"{ROOT}/tests/hostcheck/target/release/hostcheck"
U32, AMT = 2**32 - 1, 2**55 - 1
tmp = tempfile.mkdtemp()

def build(name, src):
    path = f"{tmp}/{name}"
    open(path + ".cable", "w").write(src)
    r = subprocess.run([BAREC, path + ".cable", path + ".wasm"], capture_output=True, text=True, timeout=10)
    return path + ".wasm", r.returncode == 0, r.stdout

class Refused(str): """The host refused the call; the text is its reason."""

def run(wasm, calls, ctor=None, uncached=False):
    """Per call: the printed value or a Refused, plus everything the host printed about it."""
    args = [HOST, wasm] + (["--ctor", ctor] if ctor else []) + (["--uncached"] if uncached else [])
    for i, c in enumerate(calls): args += (["--"] if i else []) + c.split()
    out = subprocess.run(args, capture_output=True, text=True, timeout=50)
    text, results, simulated = out.stdout + out.stderr, [], ""
    for b in re.split(r"(?m)^(?=invoke |create: |upload: |module )", text):
        if m := re.match(r"invoke .*?: simulation reports (.*)", b): simulated = m.group(1)
        elif m := re.match(r"invoke .*?: ok (.*)", b): results.append((m.group(1), b)); simulated = ""
        elif m := re.match(r"invoke .*?: FAILED (.*)", b): results.append((Refused(simulated or m.group(1)), b)); simulated = ""
    return results, re.search(r"(?m)^create: ok", text) is not None, text

failures = []
def check(ok, what, detail=""):
    if not ok: failures.append(f"{what}\n{detail}")

TOKEN = open(f"{ROOT}/lang/examples/token.cable").read()
COUNTER = open(f"{ROOT}/lang/examples/counter.cable").read()
TRAP, DIV, AUTH, MISSING = Refused("Error(WasmVm, InvalidAction)"), Refused("Error(WasmVm, ArithDomain)"), Refused("Error(Auth"), Refused("Error(Storage, MissingValue)")
def code(n): return Refused(f"Error(Contract, #{n})")
CASES = [  # name, source, constructor, [(call, expected value or the reason it must be refused)]
    ("counter", COUNTER, None, [("increment", "U32(1)"), ("increment", "U32(2)")]),
    ("token", TOKEN, "source", [
        ("mint source source i128:100", "Void"), ("balance_of source", "I128:100"), ("transfer source self i128:30", "Void"),
        ("balance_of source", "I128:70"), ("balance_of self", "I128:30"), ("total", "I128:100"), ("transfer source source i128:5", "Void"), ("balance_of source", "I128:70")]),
    ("token_overdraw", TOKEN, "source", [("mint source self i128:5", "Void"), ("transfer source self i128:1", code(2))]),
    ("token_negative", TOKEN, "source", [("transfer source self i128:-1", TRAP)]),
    ("token_huge", TOKEN, "source", [(f"mint source self i128:{AMT+1}", TRAP)]),
    ("guard", "state admin: address\nfn set(who: address) { admin = who }\nfn only(by: address) -> u32 { auth by if by != admin { fail 1 } return 5 }", None, [
        ("set source", "Void"), ("only source", "U32(5)"), ("set self", "Void"), ("only source", code(1))]),
    ("token_wrong_type", TOKEN, "source", [("balance_of 5", TRAP)]),
    ("token_no_direct_init", TOKEN, "source", [("__constructor self", Refused("Error(Context, InvalidAction)"))]),
    ("logic", """state n: u32
fn a(x: u32) -> bool { return (x > 3 and x < 10) or x == 100 }
fn b(x: u32) -> bool { return not (x > 3) and has n }
fn c(x: u32) -> u32 { if x == 0 { return 10 } else if x == 1 { return 20 } else { return 30 } }
fn d(x: u32) -> u32 { let i = 0  let s = 0  while i < x { i = i + 1  s = s + i } return s }
fn e(x: bool) -> bool { return not x }
fn f() -> bool { return has n and n > 5 }
fn g(x: symbol) -> bool { return x == 'hello' }
fn h(x: u32) { if x == 1 { fail 7 } n = x }""", None, [
        ("a 5", "Bool(true)"), ("a 3", "Bool(false)"), ("a 100", "Bool(true)"), ("b 1", "Bool(false)"), ("c 0", "U32(10)"), ("c 1", "U32(20)"), ("c 9", "U32(30)"),
        ("d 100", "U32(5050)"), ("e bool:true", "Bool(false)"), ("f", "Bool(false)"), ("h 6", "Void"), ("f", "Bool(true)"), ("b 1", "Bool(true)"), ("g sym:hello", "Bool(true)"), ("g sym:world", "Bool(false)")]),
    ("mul_wraps_64_bits", "fn f(x: amount, y: amount) -> amount { return x * y }", None, [ # each product is 0 or tiny modulo 2^64
        ("f i128:0 i128:5", "I128:0"), ("f i128:134217728 i128:134217728", "I128:18014398509481984"), (f"f i128:{2**32} i128:{2**32}", TRAP)]),
    ("mul_wraps_to_small", "fn f(x: amount, y: amount) -> amount { return x * y }", None, [(f"f i128:{2**40 + 2**4} i128:{2**24}", TRAP)]),
    ("auth_is_asked", "fn f(by: address) -> u32 { auth by return 1 }", None, [("f source", "U32(1)"), ("f self", AUTH)]), # nobody can sign for the contract
    ("maps_apart", """state a[u32]: u32
state b[u32]: u32
fn put(i: u32, v: u32) { a[i] = v }
fn other(i: u32) -> u32 { return b[i] }""", None, [("put 1 11", "Void"), ("other 1", "U32(0)")]),
    ("maps_apart_all", """state a[address]: u32
state b[symbol]: u32
state c[amount]: u32
state d[u32]: u32
state e[address]: u32
state f[u32]: u32
state g[u32]: u32
fn put(w: address, s: symbol, n: amount, i: u32) { a[w] = 1 b[s] = 2 c[n] = 3 d[i] = 4 e[w] = 5 f[i] = 6 g[i] = 7 }
fn get(w: address, s: symbol, n: amount, i: u32) -> u32 { return (((((a[w] * 10 + b[s]) * 10 + c[n]) * 10 + d[i]) * 10 + e[w]) * 10 + f[i]) * 10 + g[i] }""", None, [
        ("put source sym:x i128:4 4", "Void"), ("get source sym:x i128:4 4", "U32(1234567)"), ("get self sym:x i128:4 4", "U32(234067)")]),
    ("unwritten", "state on: bool\nstate m[u32]: bool\nstate n: amount\nfn f() -> bool { return on }\nfn g(i: u32) -> bool { return m[i] }\nfn h() -> amount { return n }", None, [("f", "Bool(false)"), ("g 1", "Bool(false)"), ("h", "I128:0")]),
    ("fail_code", "fn f(x: u32) { if x == 1 { fail 7 } }", None, [("f 0", "Void"), ("f 1", code(7))]),
    ("not_not", "fn f(x: bool) -> bool { return not not x }\nfn g(x: bool) -> bool { return not not not x }", None, [("f bool:true", "Bool(true)"), ("g bool:true", "Bool(false)")]),
    ("bool_type", "fn f(x: bool) -> bool { return x }", None, [("f bool:true", "Bool(true)"), ("f 1", TRAP)]),
    ("maps", """state a[u32]: u32
state b[symbol]: address
fn put(i: u32, v: u32) { a[i] = v }
fn get(i: u32) -> u32 { return a[i] }
fn name(s: symbol, w: address) { b[s] = w }
fn who(s: symbol) -> address { return b[s] }
fn known(s: symbol) -> bool { return has b[s] }""", None, [
        ("put 1 11", "Void"), ("put 2 22", "Void"), ("get 1", "U32(11)"), ("get 2", "U32(22)"), ("get 3", "U32(0)"), ("known sym:me", "Bool(false)"), ("name sym:me source", "Void"), ("known sym:me", "Bool(true)")]),
    ("maps_missing", "state b[symbol]: address\nfn who(s: symbol) -> address { return b[s] }", None, [("who sym:me", MISSING)]),
]
def same(got, want):
    if isinstance(want, Refused) or isinstance(got, Refused): return isinstance(got, Refused) and isinstance(want, Refused) and got.startswith(want)
    if want.startswith("I128:"): return got == f"I128(Int128Parts {{ hi: 0, lo: {want[5:]} }})"
    return got == want

def events():
    """An event must carry its topics in order and its value."""
    wasm, ok, plan = build("events", "fn f(a: symbol, n: amount) { emit 'topic', a, 7: n }")
    got, _, text = run(wasm, ["f sym:abc i128:258"])
    symbol = lambda s: "0000000f" + len(s).to_bytes(4, "big").hex() + s.encode().ljust((len(s) + 3) // 4 * 4, b"\0").hex()
    want = "00000003" + symbol("topic") + symbol("abc") + "0000000300000007" + "0000000a" + (258).to_bytes(16, "big").hex()
    check(re.search(rf"(?m)^  event .*{want}$", text) is not None, "the event is not what was emitted", want + "\n" + text)

def footprint_ok(plan, call, block):
    """The entries the host really used must be exactly those the compiler predicted."""
    line = next(l for l in plan.splitlines() if l.startswith(f"fn {call.split()[0]} "))
    rw_inst = any("LedgerKeyContractInstance" in l and l.strip().startswith("rw") for l in block.splitlines())
    rw_data = sum(l.strip().startswith("rw ContractData") and "LedgerKeyContractInstance" not in l for l in block.splitlines())
    ro_data = sum(l.strip().startswith("ro ContractData") and "LedgerKeyContractInstance" not in l for l in block.splitlines())
    args = call.split()[1:]
    keys = {}
    for kind, s, p in re.findall(r"(write|read)=(\d+)\[(\d+)\]", line):
        k = (s, args[int(p)]); keys[k] = keys.get(k, False) or kind == "write"
    return rw_inst <= ("instance=write" in line) and rw_data <= sum(keys.values()) and rw_data + ro_data <= len(keys)

def work_ok(plan, call, block):
    """The call must have needed fewer instructions than the compiler says to declare."""
    declared = int(re.search(rf"(?m)^fn {call.split()[0]} .*cpu=(\d+)", plan).group(1))
    return all(int(n) < declared for n in re.findall(r"(?m)^  cpu (\d+)", block))

def fixed(case):
    name, src, ctor, calls = case
    wasm, ok, plan = build(name, src)
    if not ok: return check(False, name, plan)
    got, created, text = run(wasm, [c for c, _ in calls], ctor)
    check(created, name + ": not created", text)
    for i, (call, want) in enumerate(calls):
        value = got[i][0] if i < len(got) else "nothing"
        check(same(value, want), f"{name}: {call} gave {value!r}, expected {want!r}", got[i][1] if i < len(got) else text[-600:])
        if not isinstance(value, Refused) and value != "nothing": check(footprint_ok(plan, call, got[i][1]), f"{name}: {call} touched something the compiler did not predict", plan + got[i][1])
        if i < len(got): check(work_ok(plan, call, got[i][1]), f"{name}: {call} needed more instructions than declared", plan + got[i][1])

REJECT = {
    "and with or": "fn f(a: bool, b: bool, c: bool) -> bool { return a or b and c }", "or with and": "fn f(a: bool, b: bool, c: bool) -> bool { return a and b or c }",
    "computed index": "state a[u32]: u32\nfn f(x: u32) { let y = x + 1 a[y] = 1 }", "missing return": "fn f(x: u32) -> u32 { if x == 1 { return 1 } }",
    "mixed types": "fn f(x: u32, y: amount) -> amount { return x + y }", "bool arithmetic": "fn f(x: bool) -> u32 { return x + 1 }",
    "assign to parameter": "fn f(x: u32) { x = 1 }", "auth on a local": "fn f(x: address) { let y = x auth y }", "auth twice": "fn f(x: address) { auth x auth x }",
    "auth in init": "init(x: address) { auth x }\nfn f() {}", "reserved name": "fn __f() {}", "long symbol": "fn f() -> symbol { return 'abcdefghij' }",
    "unknown name": "fn f() -> u32 { return nope }", "duplicate function": "fn f() {}\nfn f() {}", "unclosed": "fn f() {", "code after return": "fn f() -> u32 { return 1 let x = 2 }",
    "compare address with number": "fn f(x: address) -> bool { return x == 1 }", "u32 product as amount": "fn f(x: u32, y: amount) -> amount { return 2 * x + y }", "empty": "", "fail without a number": "fn f() { fail x = 1 }", "return without a value": "fn f() -> u32 { return }", "nested expressions": "fn f() -> u32 { return " + "(" * 100000 + "1", "nested blocks": "fn f() { " + "if true { " * 20000, "else-if chain": "fn f(x: u32) { if x == 0 {} " + "else if x == 1 {} " * 10000 + "}", "bool index": "state a[bool]: u32\nfn f() {}",
}
def rejected(item):
    name, src = item
    _, ok, out = build("reject_" + re.sub(r"\W", "_", name), src)
    check(not ok and re.match(r".*:\d+: .", out) is not None, f"should be refused with a line and a reason: {name}", src[:300] + out[:300])

LONG = {  # one statement repeated: the most expensive ways found to spend instructions without a loop
    "emit an address": ("", "a: address", "emit 'x', a: a", "source"), "emit an amount": ("", "a: address", "emit 'x', a: amount(1)", "source"),
    "write a map": ("state m[address]: address", "a: address", "m[a] = a", "source"), "change a map": ("state m[address]: amount", "a: address", "m[a] = m[a] + amount(1)", "source"),
    "second map": ("state l[address]: address\nstate m[address]: address", "a: address", "m[a] = a", "source"), "number index": ("state m[amount]: address", "i: amount, a: address", "m[i] = a", f"i128:{AMT} source"),
    "write a value": ("state o: address", "a: address", "o = a", "source"), "large amounts": ("state m[address]: amount", "a: address, n: amount", "m[a] = n", f"source i128:{AMT}"),
}
def long(item):
    (name, (state, params, line, args)), n = item
    wasm, ok, plan = build(f"long_{re.sub(' ', '_', name)}_{n}", f"{state}\nfn f({params}) {{\n" + f"  {line}\n" * n + "}")
    if not ok: return check(False, f"{name} x {n} did not compile", plan)
    got, _, text = run(wasm, [f"f {args}"], uncached=True)
    check(len(got) == 1 and not isinstance(got[0][0], Refused) and work_ok(plan, "f", got[0][1]), f"{name} x {n}: needed more instructions than declared", plan + text[-400:])

class Trap(Exception): pass
def expr(r, t, depth):
    """A random expression as (text, function of the arguments giving its value or raising Trap)."""
    top = U32 if t == "u32" else AMT
    if depth == 0 or r.random() < .2:
        if r.random() < .6: i = r.randrange(2); return ("xy"[i], lambda a, i=i: a[i])
        v = r.choice([0, 1, 2, 3, 7, r.randrange(1000), r.randrange(U32)]); return (str(v) if t == "u32" else f"amount({v})", lambda a, v=v: v)
    o = r.choice("+-*/%")
    (ls, lf), (rs, rf) = expr(r, t, depth - 1), expr(r, t, depth - 1)
    def value(a):
        x, y = lf(a), rf(a)
        if o in "/%" and y == 0: raise Trap
        v = {"+": lambda: x + y, "-": lambda: x - y, "*": lambda: x * y, "/": lambda: x // y, "%": lambda: x % y}[o]()
        if not 0 <= v <= top: raise Trap
        return v
    return f"({ls} {o} {rs})", value
def fuzz(seed):
    r = random.Random(seed)
    t = r.choice(["u32", "amount"]); top = U32 if t == "u32" else AMT
    fns = [expr(r, t, 3) for _ in range(20)]
    wasm, ok, out = build(f"fuzz{seed}", "\n".join(f"fn f{i}(x: {t}, y: {t}) -> {t} {{ return {s} }}" for i, (s, _) in enumerate(fns)))
    if not ok: check(False, f"fuzz {seed} did not compile", out); return 0
    pick = lambda: r.choice([0, 1, 2, top, top - 1, top // 2, int(top ** .5), int(top ** .5) + 1, r.randrange(top), r.randrange(1000)])
    calls, wants = [], []
    for i, (s, f) in enumerate(fns):
        a = (pick(), pick())
        try: want = f(a)
        except Trap: want = None
        calls.append((f"f{i} " + " ".join(str(v) if t == "u32" else f"i128:{v}" for v in a), s, None if want is None else (f"U32({want})" if t == "u32" else f"I128:{want}")))
    good = [c for c in calls if c[2] is not None]; traps = [c for c in calls if c[2] is None][:3]  # a trap ends the run, so each gets its own
    if good:
        got, _, text = run(wasm, [c[0] for c in good])
        for i, (c, s, w) in enumerate(good): check(i < len(got) and same(got[i][0], w), f"fuzz {seed}: {s} with {c}: got {got[i][0] if i < len(got) else 'nothing'}, expected {w}")
    for c, s, _ in traps:
        got, _, text = run(wasm, [c]); check(len(got) == 1 and (same(got[0][0], TRAP) or same(got[0][0], DIV)), f"fuzz {seed}: {s} with {c} should trap", text[-400:])
    return len(good) + len(traps)

seeds = int(sys.argv[1]) if len(sys.argv) > 1 else 60
with ThreadPoolExecutor(max(2, (os.cpu_count() or 4) // 2)) as pool:
    events(); list(pool.map(fixed, CASES)); list(pool.map(rejected, REJECT.items())); list(pool.map(long, [(i, n) for i in LONG.items() for n in (1, 30, 300, 900)])); n = sum(pool.map(fuzz, range(seeds)))
print(f"{sum(len(c[3]) for c in CASES)} fixed calls, {len(REJECT)} rejected programs, {4 * len(LONG)} long programs, {n} random arithmetic calls")
for f in failures[:6]: print("FAIL", f)
print(f"{len(failures)} FAILED" if failures else "all passed"); sys.exit(bool(failures))
