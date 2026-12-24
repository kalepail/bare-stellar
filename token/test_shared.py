#!/usr/bin/env python3
"""The earlier shared-instance token in shared.wat, in Stellar's own contract host. Offline, about a minute. testnet.py does it for real.

bytes     published.wat, published.txt and published.br are the same 676 bytes
random    random calls, sensible and absurd, against a model in a few lines: what each one returns, and everything that is stored
crafted   what somebody could pass that is not what it should be, and who has to agree
changes   every byte is changed, one more and one less. Is it noticed? Seven that do the same are listed

Needs wat2wasm, brotli, tests/hostcheck, and `npm install` in site/ for Base2048. SEED=N, ROUNDS=N. test.py NAME... runs only those.
"""
import base64, concurrent.futures, json, os, random, re, subprocess, sys

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIR, HOST = "build/token-test" + "".join("-" + a for a in sys.argv[1:]), "tests/hostcheck/target/release/hostcheck"
os.makedirs(DIR, exist_ok=True)
BIG, NOW, MOST = 2**127, 1000, 3110399                                          # MOST: ledgers that something can be kept from now
WHO = ["acct:7", "acct:8", "acct:9", "contract:5"]                              # 7 is the admin and sends if nothing is said. Nobody can agree for 5
def n4(n): return n.to_bytes(4, "big")
def i128(n): return n4(10) + (n % 2**128).to_bytes(16, "big")
def address(w): return n4(18) + (n4(1) if w[0] == "c" else n4(0) * 2) + bytes([int(w.split(":")[1])]) * 32
def muxed(w): return "val:" + (n4(18) + n4(5 if w[0] == "c" else 2) + bytes(7) + b"\7" + bytes([int(w.split(":")[1])]) * 32).hex()
def table(*kv): return "val:" + (n4(17) + n4(1) + n4(len(kv)) + b"".join(k + v for k, v in kv)).hex()
def crc16(b):
    c = 0
    for x in b:
        c ^= x << 8
        for _ in range(8): c = (c << 1 ^ (0x1021 if c & 0x8000 else 0)) & 0xffff
    return c.to_bytes(2, "little")
TEXT = {base64.b32encode((b := bytes([(2 if w[0] == "c" else 6) << 3]) + bytes([int(w[-1])]) * 32) + crc16(b)).decode(): w for w in WHO}


class Token:
    """What it should do. A call returns what the host prints, or None if it has to fail, and then nothing changes."""
    def __init__(s): s.has, s.may, s.now = {}, {}, NOW
    def left(s, a, b): n, end = s.may.get((a, b), (0, 0)); return n if end >= s.now else 0
    def move(s, a, b, n): # None: from or to nowhere
        if not 0 <= n < BIG or (a and s.has.get(a, 0) < n): return False
        if b and s.has.get(b, 0) - (n if a == b else 0) + n >= BIG: return False
        if a: s.has[a] = s.has.get(a, 0) - n
        if b: s.has[b] = s.has.get(b, 0) + n
        return True
    def spend(s, by, a, n):
        if not 0 <= n <= s.left(a, by): return False
        if s.may.get((a, by), (0, 0))[1] >= s.now: s.may[a, by] = (s.may[a, by][0] - n, s.may[a, by][1])
        return True
    def call(s, sender, f, *x):
        if f == "balance": return s.has.get(x[0], 0)
        if f == "allowance": return s.left(*x)
        if f == "decimals": return "U32(0)"
        if f in ("name", "symbol"): return f'String("{next(t for t, w in TEXT.items() if w == WHO[0])}")'
        if sender != (WHO[0] if f == "mint" else x[0]): return None
        keep = dict(s.has), dict(s.may)
        if f == "approve":
            a, b, n, end = x
            ok = 0 <= n < BIG and (end >= s.now or not n) and 0 <= end <= s.now + MOST
            if ok: s.may[a, b] = (n, end)
        else: ok = {"mint": lambda to, n: s.move(None, to, n), "transfer": s.move, "burn": lambda a, n: s.move(a, None, n),
                    "transfer_from": lambda by, a, b, n: s.spend(by, a, n) and s.move(a, b, n), "burn_from": lambda by, a, n: s.spend(by, a, n) and s.move(a, None, n)}[f](*x)
        if not ok: s.has, s.may = keep
        return "Void" if ok else None

def step(dice, t):
    """A random call: its words, and what should come of it."""
    if dice.random() < .08: n = dice.choice([1, 5, 40]); t.now += n; return ["later", str(n)], None
    f = dice.choice(["mint", "transfer", "transfer", "transfer", "approve", "approve", "transfer_from", "transfer_from", "burn", "burn_from", "balance", "allowance", "decimals", "name", "symbol"])
    a, b, by = (dice.choice(WHO) for _ in "abc")
    sender = dice.choice([a, a, a, WHO[0]]) if a[0] != "c" else WHO[1]
    if f in ("transfer_from", "burn_from") and t.may and dice.random() < .8: a, by = dice.choice(list(t.may))
    if f in ("transfer_from", "burn_from") and by[0] != "c" and dice.random() < .9: sender = by
    if f == "allowance" and t.may and dice.random() < .7: a, b = dice.choice(list(t.may))
    if f == "mint" and dice.random() < .8: sender = WHO[0]
    top = min(t.has.get(a, 0), t.left(a, by)) if f in ("transfer_from", "burn_from") else t.has.get(a, 0)
    n = dice.choice([0, 1, top, top, top + 1, dice.randrange(top + 1), dice.randrange(top + 1), dice.randrange(1, 10**6), 2**55 - 1, 2**55, 2**63, 2**64 - 1, 2**64, 2**64 + 5, BIG - 1, -1, -2**55 - 1, -BIG, dice.randrange(2**100)])
    n = max(-BIG, min(BIG - 1, n))
    end = t.now + dice.choice([-1, 0, 1, 10, 30, 1000, MOST, MOST + 1, -t.now])
    x = {"mint": [b, n], "transfer": [a, b, n], "approve": [a, b, n, end], "transfer_from": [by, a, b, n], "burn": [a, n], "burn_from": [by, a, n], "balance": [a], "allowance": [a, b]}.get(f, [])
    words = [v if isinstance(v, str) else f"u32:{v}" if f == "approve" and i == 3 else f"i128:{v}" for i, v in enumerate(x)]
    if f == "transfer" and dice.random() < .3: words[1] = muxed(b)
    want = t.call(sender, f, *x)
    return ([] if sender == WHO[0] else ["@" + sender[-1]]) + ["agreed", f, *words], f"I128 {want}" if isinstance(want, int) else want

def host(wasm, calls):
    """What each call returned, None if it failed, and what was stored after it."""
    r = subprocess.run([HOST, wasm, "--ctor", WHO[0], "--state", *[w for c in calls for w in ("--", *c)][1:]], capture_output=True, text=True)
    out = []
    for part in re.split(r"^invoke ", r.stdout, flags=re.M)[1:]:
        m = re.match(r".*?: (ok (.*)|FAILED.*)", part.split("\n")[0])
        if not m: continue                                                      # what a simulation said
        v = re.fullmatch(r"I128\(Int128Parts \{ hi: (-?\d+), lo: (\d+) \}\)", m[2] or "")
        out.append((f"I128 {(int(v[1]) << 64) + int(v[2])}" if v else m[2], stored(part)))
    return out
def stored(text):
    has, may, ends, other = {}, {}, {}, []
    for k, v in re.findall(r"^  state self instance (.*) = (.*)$", text, re.M):
        who = [TEXT.get(w, w) for w in re.findall(r"\b[GC][A-Z2-7]{55}\b", k)]
        n = re.fullmatch(r"I128\(Int128Parts \{ hi: (-?\d+), lo: (\d+) \}\)", v); n = (int(n[1]) << 64) + int(n[2]) if n else v
        if k.startswith("Address"): has[who[0]] = n
        elif k.startswith("Map") and len(who) == 2: may[who[0], who[1]] = n
        elif k.startswith("Map") and len(who) == 4: ends[who[0], who[1]] = n
        else: other.append((k, n))
    return has, may, ends, sorted(other)
def differs(wasm, seed, steps=45):
    """The first thing that is not as the model says, or None."""
    dice, t, calls, want = random.Random(seed), Token(), [], []
    for _ in range(steps):
        words, w = step(dice, t)
        calls.append(words)
        if words[0] != "later": want.append((" ".join(words), w, dict(t.has), dict(t.may)))
    got = host(wasm, calls)
    if len(got) != len(want): return f"seed {seed}: {len(got)} answers to {len(want)} calls"
    for (what, w, has, may), (g, (h, m, e, other)) in zip(want, got):
        if g != w: return f"seed {seed}: {what}: {g}, not {w}"
        if {k: v for k, v in h.items() if v} != {k: v for k, v in has.items() if v}: return f"seed {seed}: {what}: balances {h}, not {has}"
        if {k: v for k, v in m.items() if v} != {k: v[0] for k, v in may.items() if v[0]}: return f"seed {seed}: {what}: allowances {m}, not {may}"
        if any(e.get(k) != f"U32({v[1]})" for k, v in may.items()) or len(e) != len(may): return f"seed {seed}: {what}: ends {e}, not {may}"
        if [o for o in other if o[1] != 0 or o[0] != "Void"] != [("Bool(false)", f"Address({next(x for x, y in TEXT.items() if y == WHO[0])})")]: return f"seed {seed}: {what}: also stored {other}"


# What could be passed for an address or an amount, and must not do anything. The allowance and its end are entries as well, and `false` is the admin.
E = address
ODD = {"void": "void", "false": "bool:false", "true": "bool:true", "a number": "u32:7", "text": "str:x", "a symbol": "sym:x", "bytes": "hex:" + "07" * 32, "a list": f"[{WHO[0]}]", "a u128": "u128:5", "an i64": "i64:5", "an empty map": table(),
       "an allowance": table((E(WHO[0]), E(WHO[1]))), "the end of one": table(((k := bytes.fromhex(table((E(WHO[0]), E(WHO[1])))[4:])), k)), "a claimable balance": "val:" + (n4(18) + n4(3) + n4(0) + b"\1" * 32).hex(), "a pool": "val:" + (n4(18) + n4(4) + b"\1" * 32).hex()}
def crafted(wasm="build/token-shared.wasm"):
    good = {"mint": ["mint", WHO[0], "i128:5"], "transfer": ["transfer", WHO[0], WHO[1], "i128:5"], "approve": ["approve", WHO[0], WHO[1], "i128:5", "u32:1100"], "burn": ["burn", WHO[0], "i128:5"],
            "transfer_from": ["transfer_from", WHO[1], WHO[0], WHO[2], "i128:5"], "burn_from": ["burn_from", WHO[1], WHO[0], "i128:5"]}
    first = [["agreed", "mint", WHO[0], "i128:1000"], ["agreed", "approve", WHO[0], WHO[1], "i128:50", "u32:1100"]]
    calls, names = [], []
    for f, words in good.items():
        at = ["@8"] if f.endswith("_from") else []
        for i in range(1, len(words)):
            for name, odd in [*ODD.items(), ("a muxed address", muxed(WHO[1]))]:
                if (f, i, name) == ("transfer", 2, "a muxed address"): continue           # the only place for one
                calls.append([*at, "agreed", *words[:i], odd, *words[i + 1:]]); names.append(f"{f} with {name} as argument {i}")
    # Without the agreement of whom it takes: `agreed` is left out, or somebody else sends it.
    for by, f in ("@9", "mint"), ("@9", "transfer"), ("@9", "approve"), ("@9", "burn"), ("@9", "transfer_from"), ("@9", "burn_from"), ("@7", "transfer_from"):
        for how in [], ["agreed"]: calls.append([by, *how, *good[f]]); names.append(f"{f} sent by {by}")
    calls += [["agreed", "__constructor", WHO[2]], ["agreed", "transfer", WHO[0]], ["agreed", "transfer", WHO[0], WHO[1], "i128:1", "void"], ["agreed", "delta", WHO[0]]]; names += ["the constructor again", "too few", "too many", "no such function"]
    def some(part):
        got = host(wasm, first + [c for c, _ in part])
        if len(got) != len(part) + 2 or got[0][0] != "Void" or got[1][0] != "Void": return [f"it could not start: {len(got)}"]
        return [f"{n}: {g[0]}" for (_, n), g in zip(part, got[2:]) if g[0] is not None or g[1] != got[1][1]]
    jobs = list(zip(calls, names))
    with concurrent.futures.ThreadPoolExecutor(8) as pool: wrong = [w for x in pool.map(some, [jobs[i::12] for i in range(12)]) for w in x]
    # And what has to work: a muxed receiver of either kind gets it on the address inside.
    got = host(wasm, [first[0], ["agreed", "transfer", WHO[0], muxed(WHO[1]), "i128:7"], ["agreed", "transfer", WHO[0], muxed(WHO[3]), "i128:9"]])
    if got[-1][1][0] != {WHO[0]: 984, WHO[1]: 7, WHO[3]: 9}: wrong.append(f"muxed: {got[-1]}")
    # A near-limit spender occupied 65,528 bytes of the published contract instance.
    huge = host(wasm, [["@8", "agreed", "approve", WHO[1], "hex:" + "00" * 21704, "i128:0", "u32:0"]])
    if len(huge) != 1 or huge[0][0] is not None or huge[0][1][1:] != ({}, {}, [("Bool(false)", f"Address({next(x for x, y in TEXT.items() if y == WHO[0])})")]):
        wrong.append("approve accepted a 21,704-byte spender")
    # A zero amount can reach the balance write with an arbitrary `from` value.
    for f, tail in (("burn_from", []), ("transfer_from", [WHO[2]])):
        huge_from = host(wasm, [["@8", "agreed", f, WHO[1], "hex:" + "00" * 65300, *tail, "i128:0"]])
        if len(huge_from) != 1 or huge_from[0][0] is not None or huge_from[0][1][0]:
            wrong.append(f"{f} accepted a 65,300-byte from")
    return wrong, len(jobs) + 6


def bytes_():
    wasm = open("build/token-published.wasm", "rb").read()
    js = "const{decode,encode}=require('base2048'),z=require('zlib'),t=require('fs').readFileSync(0,'utf8').trim(),b=Buffer.from(decode(t));if(encode(b)!==t)throw 1;process.stdout.write(z.brotliDecompressSync(b))"
    tweet = subprocess.run(["node", "-e", js], input=open("token/published.txt", "rb").read(), cwd="site", capture_output=True).stdout
    small = subprocess.run(["brotli", "-q", "11", "-w", "16", "-c", "build/token-published.wasm"], capture_output=True).stdout
    safe = subprocess.run(["brotli", "-q", "11", "-w", "16", "-c", "build/token-shared.wasm"], check=True, capture_output=True).stdout
    measure = "const b=require('base2048'),t=require('twitter-text'),s=b.encode(require('fs').readFileSync(0));console.log(JSON.stringify(t.parseTweet(s)))"
    post = json.loads(subprocess.run(["node", "-e", measure], input=safe, cwd="site", check=True, capture_output=True).stdout)
    print(f"  {len(wasm)} bytes, {len(small)} with Brotli, {len(open('token/published.txt').read().strip())} characters")
    print(f"  revised: {len(open('build/token-shared.wasm', 'rb').read())} bytes, {len(safe)} with Brotli, {post['weightedLength']}/280 weighted characters")
    return tweet == wasm and small == open("token/published.br", "rb").read() and post["valid"] and post["weightedLength"] <= 280
def random_():
    n, seed = int(os.environ.get("ROUNDS", 300)), int(os.environ.get("SEED", 1)) * 100000
    with concurrent.futures.ThreadPoolExecutor(8) as pool: wrong = [w for w in pool.map(lambda i: differs("build/token-shared.wasm", seed + i), range(n)) if w]
    # The model must see calls work and fail, or it proves nothing.
    dice, t, tally = random.Random(seed), Token(), {}
    for _ in range(20000):
        words, w = step(dice, t)
        if words[0] == "later": continue
        k = words[words.index("agreed") + 1]; tally.setdefault(k, [0, 0])[w is None] += 1
        if sum(map(sum, tally.values())) % 45 == 0: t = Token()
    print(f"  {n} worlds with 45 steps. Of each function's calls these many work: " + ", ".join(f"{k} {100 * a // (a + b)}%" for k, (a, b) in sorted(tally.items())))
    for w in wrong[:5]: print("  WRONG", w)
    return not wrong and all(a > 50 for a, _ in tally.values())
def crafted_():
    wrong, n = crafted()
    print(f"  {n} crafted calls"); [print("  WRONG", w) for w in wrong[:10]]
    published = host("build/token-published.wasm", [["@8", "agreed", "approve", WHO[1], "hex:" + "00" * 21704, "i128:0", "u32:0"]])
    if len(published) != 1 or published[0][0] != "Void" or len(published[0][1][3]) != 3:
        wrong.append("published attack no longer reproduces")
    [print("  WRONG", w) for w in wrong[10:]]
    return not wrong
def changes():
    code = open("build/token-shared.wasm", "rb").read()
    def job(at):
        i, d = at
        path = f"{DIR}/{i}{d}.wasm"
        open(path, "wb").write(code[:i] + bytes([(code[i] + d) % 256]) + code[i + 1:])
        try:
            for seed in range(12):
                if differs(path, seed): return None
            return None if crafted(path)[0] else at
        finally: os.remove(path)
    if differs("build/token-shared.wasm", 0): return False
    with concurrent.futures.ThreadPoolExecutor(8) as pool: missed = [m for m in pool.map(job, [(i, d) for i in range(len(code)) for d in (1, -1)]) if m]
    print(f"  {2 * len(code)} changes to the bytes, all noticed but {len(missed)}: {' '.join(f'{i}{d:+}' for i, d in missed)}")
    return set(missed) <= HARMLESS
HARMLESS = { # these do the same
    (303, -1), (575, 1), (624, -1),   # signed or not, for numbers that are never negative, or are refused later for being it
    (471, -1), (650, 1),              # void and void, or 0 and 2: every way to put them together gives 2
    (647, 1),                         # a sign gives storage type 3 instead of -1, and the host refuses both
    (681, -1),                        # says it was made for protocol 29
}


subprocess.run(["wat2wasm", "token/shared.wat", "-o", "build/token-shared.wasm"], check=True)
subprocess.run(["wat2wasm", "token/published.wat", "-o", "build/token-published.wasm"], check=True)
good = True
for name, f in {"bytes": bytes_, "random": random_, "crafted": crafted_, "changes": changes}.items():
    if sys.argv[1:] and name not in sys.argv[1:]: continue
    ok = f(); print("ok    " if ok else "FAIL  ", name, flush=True); good &= ok
print("all passed" if good else "FAILED")
sys.exit(not good)
