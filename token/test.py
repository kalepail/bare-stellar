#!/usr/bin/env python3
"""The per-entry token (token/token.wat) in Stellar's own Protocol 30 host, with what core checks before it: `hostcheck --network`.

size      wat2wasm, brotli -q 11 -w 16, Base2048 and twitter-text; token.wasm, token.br and tweet.txt are what token.wat gives
random    random calls against a model in a few lines, with jumps in time that archive everything: results, every stored entry, admin, instance size
crafted   values that are not what they should be, and calls without the agreement they need
constructor rejects malformed admin values before creating a broken token
entries   how long keys are, what each call touches, what is restored, that the instance does not grow, that nobody shares an entry
changes   every byte one more and one less: is it noticed?

Needs tests/hostcheck built, and `npm ci` in site/ for base2048 and twitter-text. SEED=N ROUNDS=N PART=I/N (of random and changes).
usage: test.py [NAME...] [--wat FILE]
"""
import concurrent.futures as cf, json, os, random, re, subprocess, sys
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
os.environ.setdefault("NODE_PATH", "site/node_modules")
args = sys.argv[1:]; WAT = "token/token.wat"
if "--wat" in args: i = args.index("--wat"); WAT = args[i + 1]; del args[i:i + 2]
import importlib.util
# The old test's helpers: addresses, the odd values. It runs when imported, so only its definitions are taken.
src = open("token/test_shared.py").read().split("\nsubprocess.run([")[0].replace("os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))", "").replace('"build/token-test" + "".join("-" + a for a in sys.argv[1:])', '"build/token-test-shared"')
old = {"__name__": "old", "__file__": os.path.abspath("token/test_shared.py")}; exec(compile(src, "token/test_shared.py", "exec"), old)
WHO, TEXT, ODD, muxed, BIG, HOST, DIR, table, address = (old[k] for k in ("WHO", "TEXT", "ODD", "muxed", "BIG", "HOST", "DIR", "table", "address"))
WASM = f"{DIR}/{os.getpid()}.wasm"; MOST = 2**32 - 1; NOW = 1000
part, parts = map(int, os.environ.get("PART", "0/1").split("/"))

class Token(old["Token"]):
    """As the old model, but an approval may end at any ledger: SEP-41 has no upper limit, and nothing here depends on how long an entry lives."""
    def call(s, sender, f, *x):
        if f != "approve": return super().call(sender, f, *x)
        a, b, n, end = x
        if sender != a or not 0 <= n < BIG or (n and end < s.now): return None
        s.may[a, b] = (n, end); return "Void"

def spend(dice, t):
    """A call that has to work and moves something: an approval that is live and covered is spent, or what is missing for one is made."""
    accounts = [w for w in WHO if w[0] == "a"]
    good = [(a, by, top) for (a, by) in t.may if by[0] == "a" and (top := min(t.has.get(a, 0), t.left(a, by))) > 0]
    if good:
        a, by, top = dice.choice(good); n = dice.choice([1, top, dice.randint(1, top)]); to = dice.choice(WHO)
        f, x = dice.choice([("transfer_from", [by, a, to, n]), ("burn_from", [by, a, n])])
    elif rich := [a for a in accounts if t.has.get(a, 0) > 0]:
        a = dice.choice(rich); by = dice.choice([w for w in accounts if w != a]); f, x = "approve", [a, by, dice.choice([5, t.has[a], 2**64 + 5, BIG - 1]), t.now + dice.choice([0, 9, 5_000_000])]
    else: f, x = "mint", [dice.choice(accounts), dice.choice([7, 2**56, 2**64 - 1, 2**100])]
    by = WHO[0] if f == "mint" else x[0]; return call(t, by, f, *x)
def call(t, by, f, *x):
    words = [v if isinstance(v, str) else f"u32:{v}" if f == "approve" and i == 3 else f"i128:{v}" for i, v in enumerate(x)]
    want = t.call(by, f, *x); return ["@" + by[-1], "agreed", f, *words], f"I128 {want}" if isinstance(want, int) else want
def step(dice, t):
    if dice.random() < .35: return spend(dice, t)
    if dice.random() < .10: n = dice.choice([1, 5, 40, 720, 130_000, 4_000_000]); t.now += n; return ["later", str(n)], None
    while True:
        keep = dict(t.has), dict(t.may)
        words, w = old["step"](dice, t)
        if words[0] == "later": t.now -= int(words[1]); continue
        if "approve" in words:                                     # ends of its own: up to the last ledger there is
            t.has, t.may = keep; i = words.index("approve"); end = max(0, t.now + dice.choice([-1, 0, 1, 10, 30, 1000, 200_000, MOST - t.now, -t.now]))
            words[-1] = f"u32:{end}"; name = lambda x: x
            w = t.call(WHO[0] if words[0] == "agreed" else next(x for x in WHO if x[-1] == words[0][1:] and x[0] == "a"), "approve", words[i + 1], words[i + 2], int(words[i + 3][5:]), end)
        return words, w

def number(v):
    n = re.fullmatch(r"I128\(Int128Parts \{ hi: (-?\d+), lo: (\d+) \}\)", v); return (int(n[1]) << 64) + int(n[2]) if n else v
def host(wasm, calls, *flags):
    r = subprocess.run([HOST, wasm, "--ctor", WHO[0], "--network", "--state", *flags, *[w for c in calls for w in ("--", *c)][1:]], capture_output=True, text=True)
    if r.returncode not in (0, 1): raise SystemExit(r.stderr[:2000])
    out = []
    for text in re.split(r"^invoke ", r.stdout, flags=re.M)[1:]:
        m = [x for x in re.findall(r"^.*?: (ok (.*)|FAILED.*)", text, re.M)]
        first = re.match(r"[^\n]*?: (ok (.*)|FAILED.*)", text)
        if not first: continue                                    # what a simulation said
        lost = "FAILED by core: an entry of" in text
        out.append((None if lost or not first[2] else (f"I128 {number(first[2])}" if first[2].startswith("I128") else first[2]), text))
    return out
def stored(text):
    """Balances, ends of approvals, amounts of them, amounts under expired ones, and everything else."""
    has, ends, live, dead, other = {}, {}, {}, {}, []
    for kind, k, v in re.findall(r"^  state self (instance )?(.*?\S) = (.*)$", text, re.M):
        who = [TEXT.get(w, w) for w in re.findall(r"\b[GC][A-Z2-7]{55}\b", k)]; v = number(v)
        if not kind and k.startswith("Address(") and len(who) == 1: has[who[0]] = v
        elif not kind and len(who) == 2 and re.fullmatch(r"Map\{Address\(\w+\): Address\(\w+\)\}", k): ends[tuple(who)] = v
        elif not kind and len(who) == 2 and re.fullmatch(r"Map\{Map\{Address\(\w+\): Address\(\w+\)\}: Bool\((true|false)\)\}", k): (dead if "true" in k else live)[tuple(who)] = v
        else: other.append((kind.strip(), k, TEXT.get(v[8:-1], v) if isinstance(v, str) else v))
    return has, ends, live, dead, sorted(other)
def directed(t):
    """Who may spend what of whom: each rule once with something that works and once with what only just does not."""
    A, B, C, D = WHO; M = "later"
    for x in [(A, "mint", A, 1000), (A, "mint", B, 70), (B, "mint", B, 1), (A, "approve", A, B, 50, 3000), (A, "allowance", A, B), (A, "allowance", B, A), (B, "transfer_from", B, A, C, 20), (B, "burn_from", B, A, 5), (A, "allowance", A, B),
              (B, "transfer_from", B, A, C, 26), (C, "transfer_from", C, A, C, 1), (C, "burn_from", C, A, 1), (A, "transfer_from", A, B, A, 1), (A, "burn_from", A, B, 1), (A, "transfer_from", A, A, C, 1), (B, "transfer_from", B, B, C, 1),
              (B, "approve", B, B, 900, 3000), (B, "transfer_from", B, A, C, 26), (B, "burn_from", B, A, 26), (B, "transfer_from", B, C, B, 1), (B, "transfer_from", B, B, D, 70), (C, "approve", C, C, 9, 3000), (B, "transfer_from", B, C, B, 1),
              (A, "approve", A, C, 2000, 3000), (C, "transfer_from", C, A, D, 976), (C, "transfer_from", C, A, D, 975), (C, "burn_from", C, A, 1), (A, "allowance", A, C), (A, "mint", A, 2**64 + 5), (C, "transfer_from", C, A, B, 1025), (C, "transfer_from", C, A, B, 1),
              (A, "approve", A, C, 2**64 + 2, 3000), (C, "burn_from", C, A, 2**64 - 1), (A, "allowance", A, C), (A, "balance", A), (A, "approve", A, B, 7, 1040), M, (B, "transfer_from", B, A, B, 3), M, (B, "transfer_from", B, A, B, 1), (B, "burn_from", B, A, 1),
              (B, "burn_from", B, A, 0), (A, "allowance", A, B), (A, "approve", A, B, 1, 1040), (A, "approve", A, B, 2, 1080), (B, "burn_from", B, A, 2), (A, "approve", A, B, -1, 3000), (A, "approve", A, B, 0, 0), (A, "burn", A, 1), (A, "burn", A, -1), (B, "burn", A, 1),
              (A, "transfer", A, A, 2), (A, "transfer", A, B, 2), (A, "transfer", B, A, 1), (A, "transfer", A, B, -1), (A, "transfer", A, B, 2**70), (A, "balance", B), (A, "balance", D),
              (A, "mint", A, 9), (A, "approve", A, B, 3, 2**31), (B, "burn_from", B, A, 1), (A, "approve", A, B, 3, 2**32 - 1), (B, "burn_from", B, A, 1), (A, "allowance", A, B)]:
        if x == M: t.now += 40; yield ["later", "40"], None
        else: yield call(t, *x)
def differs(wasm, seed, steps=45):
    dice, t, calls, want = random.Random(seed), Token(), [], []
    for words, w in directed(t) if seed == "directed" else (step(dice, t) for _ in range(steps)):
        calls.append(words)
        if words[0] != "later": want.append((" ".join(words), w, dict(t.has), dict(t.may), t.now))
    got = host(wasm, calls)
    if len(got) != len(want): return f"seed {seed}: {len(got)} answers to {len(want)} calls"
    for (what, w, has, may, now), (g, text) in zip(want, got):
        h, e, live, dead, other = stored(text); bad = lambda m: f"seed {seed}: {what}: {m}"
        if g != w: return bad(f"{g}, not {w}")
        if {k: v for k, v in h.items() if v} != {k: v for k, v in has.items() if v}: return bad(f"balances {h}, not {has}")
        if e != {k: f"U32({v[1]})" for k, v in may.items()}: return bad(f"ends {e}, not {may}")
        for k, (n, end) in may.items():
            if end >= now and live.get(k, 0) != n: return bad(f"allowance {k} {live.get(k)}, not {n}")
        if any(dead.values()): return bad(f"something under an expired approval: {dead}")
        if len(other) != 1 or other[0][1:] != ("Bool(false)", WHO[0]): return bad(f"also stored {other}")
        if max(map(int, re.findall(r"\((\d+) byte key", text))) > 250: return bad("a key that is too long")
    return None

def refused(got): return [g is None for g, _ in got]
def crafted(wasm=None, some_only=False):
    wasm = wasm or WASM
    good = {"mint": ["mint", WHO[0], "i128:5"], "transfer": ["transfer", WHO[0], WHO[1], "i128:5"], "approve": ["approve", WHO[0], WHO[1], "i128:5", "u32:1100"], "burn": ["burn", WHO[0], "i128:5"],
            "transfer_from": ["transfer_from", WHO[1], WHO[0], WHO[2], "i128:5"], "burn_from": ["burn_from", WHO[1], WHO[0], "i128:5"]}
    K = table((address(WHO[0]), address(WHO[1]))); kb = bytes.fromhex(K[4:]); B = lambda b: (0).to_bytes(4, "big") + b.to_bytes(4, "big")
    odd = ODD | {"a muxed address": muxed(WHO[1]), "an amount's key": table((kb, B(0))), "an expired amount's key": table((kb, B(1)))}
    first = [["agreed", "mint", WHO[0], "i128:1000"], ["agreed", "approve", WHO[0], WHO[1], "i128:50", "u32:1100"]]
    jobs = []
    for f, words in good.items():
        at = ["@8"] if f.endswith("_from") else []
        for i in range(1, len(words)):
            for name, v in odd.items():
                if (f, i, name) != ("transfer", 2, "a muxed address"): jobs.append(([*at, "agreed", *words[:i], v, *words[i + 1:]], f"{f} with {name} as argument {i}"))
    # Nothing with an amount of zero may change anything either, whoever is named in it.
    for f in ("transfer_from", "burn_from"):
        for name, v in odd.items(): jobs.append((["@8", "agreed", f, WHO[1], v, *([WHO[2]] if f[0] == "t" else []), "i128:0"], f"{f} of nothing from {name}"))
    for name, v in odd.items(): jobs.append((["agreed", "approve", WHO[0], v, "i128:0", "u32:0"], f"approve of nothing for {name}"))
    for by, f in ("@9", "mint"), ("@9", "transfer"), ("@9", "approve"), ("@9", "burn"), ("@9", "transfer_from"), ("@9", "burn_from"), ("@7", "transfer_from"):
        for how in [], ["agreed"]: jobs.append(([by, *how, *good[f]], f"{f} sent by {by}"))
    jobs += [(["agreed", "__constructor", WHO[2]], "the constructor again"), (["agreed", "transfer", WHO[0]], "too few"), (["agreed", "transfer", WHO[0], WHO[1], "i128:1", "void"], "too many"), (["agreed", "delta", WHO[0]], "no such function")]
    # What counts: balances, approvals with their ends, that nothing is under an expired one, and the admin and the instance. The rest are
    # persistent entries under keys that are no address and no approval between two addresses, so no call with addresses reads them.
    def views(text):
        h, e, l, d, o = stored(text)
        return {k: v for k, v in h.items() if v}, e, l, {k: v for k, v in d.items() if v}, [x for x in o if x[0] or x[1] == "Bool(false)"]
    def some(p):
        got = host(wasm, first + [c for c, _ in p])
        if len(got) != len(p) + 2 or got[0][0] != "Void" or got[1][0] != "Void": return ["it could not start"], []
        wrong, mild, before = [], [], views(got[1][1])
        for (_, n), (g, text) in zip(p, got[2:]):
            now = views(text)
            if now != before: wrong.append(f"{n}: {g}, and now {now}"); before = now
            elif g is not None: mild.append(n)
        return wrong, mild
    with cf.ThreadPoolExecutor(6) as pool: res = list(pool.map(some, [jobs[i::12] for i in range(12)]))
    wrong, mild = [w for r in res for w in r[0]], sorted(m for r in res for m in r[1])
    got = host(wasm, [first[0], ["agreed", "transfer", WHO[0], muxed(WHO[1]), "i128:7"], ["agreed", "transfer", WHO[0], muxed(WHO[3]), "i128:9"]])
    if stored(got[-1][1])[0] != {WHO[0]: 984, WHO[1]: 7, WHO[3]: 9}: wrong.append("muxed")
    return wrong, mild, len(jobs) + 1
ALLOWED = re.compile(r"approve (of nothing for|with .* as argument 2)|(burn_from|transfer_from) of nothing from")

def entries():
    wrong = []
    def check(what, ok, more=""): print("  ok   " if ok else "  WRONG", what, more if not ok else ""); wrong.extend([] if ok else [what])
    A, B, C, D = WHO; far = "u32:4294967295"
    lives = lambda text: {k: int(n) for k, n in re.findall(r"^  lives (?:self Persistent )?(.*?) (-?\d+)(?: \(|$)", text, re.M)}
    touch = lambda text: {m: sorted(re.findall(rf"^  {m} ContractData \w+ \w+ (.*) \(\d+ byte key\)", text, re.M)) for m in ("ro", "rw")}
    g = host(WASM, [["agreed", "mint", A, "i128:1000"], ["agreed", "approve", A, B, "i128:50", far], ["later", "4000000"], ["balance", A], ["allowance", A, B], ["@8", "agreed", "transfer_from", B, A, C, "i128:20"], ["allowance", A, B], ["balance", C]])
    check("after 4,000,000 ledgers everything is archived, and restored it is as it was", [x[0] for x in g] == ["Void", "Void", "I128 1000", "I128 50", "Void", "I128 30", "I128 20"], [x[0] for x in g])
    check("balance and allowance restored the entries they read", all("  restores " in g[i - 1][1] for i in (2, 3)))
    check("approve gives the code and the instance the longest life there is", lives(g[1][1]).get("code") == 3110399 and lives(g[1][1]).get("LedgerKeyContractInstance") == 3110399, lives(g[1][1]))
    g = host(WASM, [["agreed", "mint", A, "i128:1000"], ["later", "200000"], ["agreed", "transfer", A, B, "i128:5"], ["balance", A]], "--no-restore")
    check("without a restoration nothing is read as zero: the transaction fails", [x[0] for x in g] == ["Void", None, None] and "is archived" in g[1][1], [x[0] for x in g])
    g = host(WASM, [["agreed", "mint", A, "i128:9"], ["agreed", "approve", A, B, "i128:5", "u32:1010"], ["later", "10"], ["allowance", A, B], ["later", "1"], ["allowance", A, B], ["@8", "agreed", "transfer_from", B, A, C, "i128:1"], ["@8", "agreed", "transfer_from", B, A, C, "i128:0"],
                    ["agreed", "approve", A, B, "i128:0", "u32:0"], ["agreed", "approve", A, B, "i128:1", "u32:1010"], ["agreed", "approve", A, B, "i128:3", "u32:1011"], ["allowance", A, B], ["later", "1"], ["allowance", A, B]])
    check("an approval holds in its last ledger and not in the next, though its entries live on", [x[0] for x in g] == ["Void", "Void", "I128 5", "I128 0", None, "Void", "Void", None, "Void", "I128 3", "I128 0"], [x[0] for x in g])
    # G and G is the longest: 44 bytes each as a value
    n = max(int(x) for x in re.findall(r"ContractData .*\((\d+) byte key\)", "".join(x[1] for x in g)))
    check("the longest key of an approval between two accounts is 164 of 250 bytes", n == 164, n)
    size = lambda text: int(re.search(r"LedgerKeyContractInstance -?\d+ \(\d+ byte key, (\d+) byte entry", text)[1])
    many = [["agreed", "mint", f"acct:{i}", "i128:5"] for i in range(20, 60)] + [["agreed", "approve", A, f"acct:{i}", "i128:5", far] for i in range(20, 60)]
    g = host(WASM, many)
    check("the instance stays as big as it was, with 40 holders and 40 approvals", len({size(x[1]) for x in g}) == 1 and all(x[0] == "Void" for x in g), {size(x[1]) for x in g})
    g = host(WASM, [["agreed", "mint", A, "i128:100"], ["@8", "agreed", "transfer", B, C, "i128:0"], ["agreed", "transfer", A, C, "i128:5"], ["balance", A], ["allowance", A, B], ["agreed", "burn", A, "i128:1"]])
    w = [touch(x[1])["rw"] for x in g]; T = {v: k for k, v in TEXT.items()}; ad = lambda *p: sorted(f"Address({T[x]})" for x in p)
    check("a transfer writes the two balances and nothing else, so other holders' transfers can run at the same time", w[2] == ad(A, C) and w[1] == ad(B, C) and w[5] == ad(A), w)
    check("balance and allowance write nothing", w[3] == w[4] == [], w)
    g = host(WASM, [["@8", "agreed", "approve", B, "hex:" + "00" * 21704, "i128:0", "u32:0"], ["@8", "agreed", "burn_from", B, "hex:" + "00" * 65300, "i128:0"], ["@8", "agreed", "approve", B, "hex:" + "00" * 160, "i128:0", "u32:0"], ["agreed", "mint", A, "i128:1"]])
    check("long values as a spender or `from`: core refuses the key, and mint still works", refused(g) == [True, True, True, False], [x[0] for x in g])
    g = host(WASM, [["agreed", "mint", A, f"i128:{BIG - 1}"], ["agreed", "mint", A, "i128:1"], ["agreed", "mint", B, f"i128:{BIG - 1}"], ["agreed", "transfer", A, B, "i128:1"], ["agreed", "transfer", A, C, f"i128:{BIG - 1}"], ["balance", C], ["agreed", "transfer", C, C, "i128:0"]])
    check("i128: the biggest number moves whole, one more is refused", [x[0] for x in g[:6]] == ["Void", None, "Void", None, "Void", f"I128 {BIG - 1}"], [x[0] for x in g])
    return not wrong

def constructor_():
    """An invalid admin must fail deployment; both account and contract addresses remain valid."""
    cases = [("bool:false", False), ("i128:5", False), ("str:bad", False),
             ("sym:bad", False), ("acct:7", True), ("contract:7", True)]
    wrong = []
    for admin, valid in cases:
        p = subprocess.run([HOST, WASM, "--ctor", admin, "--network", "--state", "name"],
                           capture_output=True, text=True)
        ok = ("create: ok Address(" in p.stdout and "invoke name: ok String(" in p.stdout)
        failed = "create: FAILED" in p.stdout and "state self Bool(false)" not in p.stdout
        if (ok if valid else failed): continue
        wrong.append(admin)
    print(f"  {len(cases)} constructor cases: " + ("all correct" if not wrong else f"wrong {wrong}"))
    return not wrong

def size_():
    js = "const b=require('base2048'),t=require('twitter-text'),z=require('zlib'),s=b.encode(require('fs').readFileSync(0)),p=t.parseTweet(s);console.log(JSON.stringify({n:p.weightedLength,valid:p.valid,s,urls:t.extractUrls(s).length,nfc:s.normalize('NFC')===s,back:z.brotliDecompressSync(Buffer.from(b.decode(s))).toString('hex')}))"
    wasm = open(WASM, "rb").read(); br = subprocess.run(["brotli", "-q", "11", "-w", "16", "-c", WASM], check=True, capture_output=True).stdout
    p = json.loads(subprocess.run(["node", "-e", js], input=br, check=True, capture_output=True).stdout)
    print(f"  {len(wasm)} bytes, {len(br)} with Brotli, {p['n']}/280 weighted characters")
    ok = p["valid"] and p["n"] <= 280 and not p["urls"] and p["nfc"] and bytes.fromhex(p["back"]) == wasm
    names = {n for n in re.findall(r'\(export "(\w+)"', open(WAT).read())}; ok &= names == set(re.findall(r'\(export "(\w+)"', open("token/token.wat").read()))
    if WAT == "token/token.wat": ok &= open("site/public/contracts/token.wasm", "rb").read() == wasm and open("site/public/contracts/token.br", "rb").read() == br and open("site/public/contracts/tweet.txt", encoding="utf8").read() == p["s"] and open("token/token.br", "rb").read() == br and open("token/tweet.txt", encoding="utf8").read() == p["s"]
    return ok
def random_():
    n, seed = int(os.environ.get("ROUNDS", 400)), int(os.environ.get("SEED", 1)) * 100000
    with cf.ThreadPoolExecutor(6) as pool: wrong = [w for w in pool.map(lambda i: differs(WASM, seed + i), range(part, n, parts)) if w]
    if (d := differs(WASM, "directed")): wrong.insert(0, d)
    tally, moved = {}, {}                                          # of the very calls that were made: how many work, and how many of those move something
    for i in range(part, n, parts):
        dice, t = random.Random(seed + i), Token()
        for words, w in (step(dice, t) for _ in range(45)):
            if words[0] == "later": continue
            k = words[words.index("agreed") + 1]; tally.setdefault(k, [0, 0])[w is None] += 1
            if w == "Void" and next(x for x in words if x.startswith("i128:")) != "i128:0": moved[k] = moved.get(k, 0) + 1
    print(f"  {len(range(part, n, parts))} worlds with 45 steps. Of each function's calls these many work: " + ", ".join(f"{k} {100 * a // (a + b)}%" for k, (a, b) in sorted(tally.items())))
    print("  and with more than zero: " + ", ".join(f"{k} {v}" for k, v in sorted(moved.items())))
    for w in wrong[:5]: print("  WRONG", w)
    return not wrong and all(a > 20 for a, _ in tally.values()) and len(moved) == 6 and min(moved.values()) > 20
def crafted_():
    wrong, mild, n = crafted(); odd = [m for m in mild if not ALLOWED.match(m)]
    print(f"  {n} crafted calls. {len(mild)} are accepted, and leave only an entry of the sender's own that nothing reads:")
    kinds = {}
    for m in mild: kinds.setdefault(re.sub(r"(with|for|from) (.*?)( as argument \d)?$", r"\1 ...\3", m), []).append(re.sub(r".*?(?:with|for|from) (.*?)(?: as argument \d)?$", r"\1", m.replace("_from", "")))
    for k, v in kinds.items(): print(f"    {k}: {', '.join(v)}")
    for w in (wrong + odd)[:10]: print("  WRONG", w)
    return not wrong and not odd
def changes():
    code = open(WASM, "rb").read(); base = crafted()[1]
    def job(at):
        i, d = at; path = f"{DIR}/{os.getpid()}-{i}{d}.wasm"
        open(path, "wb").write(code[:i] + bytes([(code[i] + d) % 256]) + code[i + 1:])
        try:
            for seed in ("directed", *range(8)):
                if differs(path, seed): return None
            w, m, _ = crafted(path); return None if w or m != base else at
        except (ValueError, IndexError, SystemExit): return None
        finally: os.remove(path)
    if differs(WASM, "directed") or differs(WASM, 0): return False
    todo = [(i, d) for i in range(len(code)) for d in (1, -1)][part::parts]
    with cf.ThreadPoolExecutor(6) as pool: missed = [m for m in pool.map(job, todo) if m]
    missed = [m for m in missed if m not in SAME] if WAT == "token/token.wat" else missed
    print(f"  {len(todo)} changes to the bytes, all noticed but {len(missed)}: {' '.join(f'{i}{d:+}' for i, d in missed)}{', besides the ones listed as doing the same' if WAT == 'token/token.wat' else ''}")
    return not missed or WAT != "token/token.wat"
SAME = {
    (322, -1), (468, -1), (576, -1),  # a comparison's 0 or 1, extended as signed
    (348, 1), (348, -1),              # 1 << s and 1 | s instead of 1 ^ s, where s is 0 or -1: 1, or no storage type
    (371, 1),                         # the low half of a negative number, which its high half has refused by then
    (572, 1), (585, 1),               # popcnt of 2 is 1, as ctz of 2 is
    (672, -1),                        # says it was made for protocol 29
}

if __name__ == "__main__":
    subprocess.run(["wat2wasm", WAT, "-o", WASM], check=True); good = True
    for name, f in {"size": size_, "random": random_, "crafted": crafted_, "constructor": constructor_, "entries": entries, "changes": changes}.items():
        if args and name not in args: continue
        ok = f(); print("ok    " if ok else "FAIL  ", name, flush=True); good &= ok
    os.remove(WASM); print("all passed" if good else "FAILED"); sys.exit(not good)
