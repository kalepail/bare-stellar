#!/usr/bin/env python3
"""Deposits, swaps, tokens and batches, with both wallets, in Stellar's own contract host.

Random calls, by the owner and by strangers, with sensible and with absurd amounts. A few lines of Python say what each one
should do, and after every call every balance has to agree, and whoever paid has to have been asked for that exact call. Then
who can use what: accounts, all four wallets, and other contracts. Then all of it with contracts that were broken on purpose, to
see that the test notices.   examples.py [NAME=FILE.wasm ...] tries other contracts instead. SEED=N, ROUNDS=N
"""
import base64, collections, concurrent.futures, functools, hashlib, os, random, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)
HOST, DIR = os.environ.get("HOSTCHECK", "tests/hostcheck/target/release/hostcheck"), os.environ.get("OUT", "build/examples")
BAREC = os.environ.get("BAREC", "build/barec")
SMALL = 1 << 55                                                 # amounts from here on do not fit in one word
SALT = "05" * 32                                                # of the fifth contract created with --with


def crc16(b):
    c = 0
    for x in b:
        c ^= x << 8
        for _ in range(8): c = (c << 1 ^ (0x1021 if c & 0x8000 else 0)) & 0xffff
    return c.to_bytes(2, "little")
ACCOUNTS = {base64.b32encode((b := bytes([6 << 3]) + bytes([n]) * 32) + crc16(b)).decode(): f"acct:{n}" for n in (7, 8, 9)}
OWNER, PEOPLE = "acct:7", ["acct:7", "acct:8", "acct:9"]


class World:
    """What everybody has. Every method returns whether the call should work, and changes nothing if not."""
    def __init__(s, supply):
        s.xlm, s.coin = collections.Counter(), collections.Counter({OWNER: supply})
        s.vault, s.safe = collections.Counter(), collections.Counter()  # deposits of XLM and of coins

    def agrees(s, sender, who): return who == sender or (sender == OWNER and who in ("self", "pool"))

    def transfer(s, token, sender, a, b, n, inside=False):
        books = getattr(s, token)
        if not (inside or s.agrees(sender, a)) or n < 0 or n > books[a] or (token == "coin" and n >= SMALL): return False
        if token == "xlm" and a in PEOPLE and books[a] - n < 10**7: return False      # an account has to keep 1 XLM
        books[a] -= n; books[b] += n
        return True

    def move(s, name, sender, who, n):                          # n > 0 is a deposit
        token = "xlm" if name == "vault" else "coin"
        if not s.agrees(sender, who) or abs(n) >= SMALL or not 0 <= getattr(s, name)[who] + n < SMALL: return False
        if not s.transfer(token, sender, *((who, name) if n >= 0 else (name, who)), abs(n), inside=True): return False
        getattr(s, name)[who] += n
        return True

    def swap(s, sender, who, a, give, take):
        b = "coin" if a == "xlm" else "xlm"
        x, y = getattr(s, a)["pool"], getattr(s, b)["pool"]
        if not s.agrees(sender, who) or not 0 <= give < SMALL or not 0 <= take < SMALL or give > getattr(s, a)[who] or take > y: return False
        if x >= SMALL or y >= SMALL: return False               # the pool stops, and its owner can still take everything out
        if (x + give - give // 256) * (y - take) < x * y: return False
        return s.transfer(a, sender, who, "pool", give, inside=True) and s.transfer(b, sender, "pool", who, take, inside=True)

    def copy(s):
        t = World(0)
        for k in "xlm", "coin", "vault", "safe": setattr(t, k, collections.Counter(getattr(s, k)))
        return t


def amount(dice, have):
    return dice.choice([0, 1, have, have + 1, -1, dice.randrange(1, 1000), dice.randrange(have + 1), dice.randrange(have + 1), dice.randrange(have + 1), dice.randrange(have + 1),
                        -dice.randrange(1, 1000), SMALL - 1, SMALL, 2 * SMALL, 256 * SMALL + 5, 512 * SMALL + 7, 2**127 - 1, -SMALL, -2**127])


def step(dice, w):
    """One random call: the words for hostcheck, and what should come of it."""
    sender = dice.choice([OWNER, OWNER, OWNER, "acct:8", "acct:9"])
    at = [] if sender == OWNER else ["@" + sender[-1]]
    who = dice.choice(["self", "self", sender, sender, *PEOPLE, "pool"])
    kind = dice.choice(["transfer", "deposit", "deposit", "withdraw", "withdraw", "swap", "swap", "swap", "batch", "wallet", "nonsense", "nonsense"])
    after = w.copy()
    token = dice.choice(["xlm", "coin"])
    if kind == "transfer":
        to, n = dice.choice(["self", "pool", "wallet", *PEOPLE]), amount(dice, getattr(w, token)[who])
        return kind, [*at, "agreed", f"{token}.transfer", who, to, f"i128:{n}"], after.transfer(token, sender, who, to, n), after
    if kind in ("deposit", "withdraw"):
        name = dice.choice(["vault", "safe"])
        n = amount(dice, getattr(w, "xlm" if name == "vault" else "coin")[who] if kind == "deposit" else getattr(w, name)[who])
        ok = n >= 0 and after.move(name, sender, who, n if kind == "deposit" else -n)
        return kind, [*at, "agreed", f"{name}.{kind}", who, f"i128:{n}"], ok, after
    if kind == "swap":
        a, b = ("xlm", "coin") if token == "xlm" else ("coin", "xlm")
        x, y = getattr(w, a)["pool"], getattr(w, b)["pool"]
        give = amount(dice, min(getattr(w, a)[who], dice.choice([1000, 10**6, 10**15])))
        kept = x + give - give // 256
        most = y - -(-x * y // kept) if give >= 0 and kept > 0 else 0       # the most that can be taken for that
        take = dice.choice([most, most, most, most + 1, most + 1, most // 2, amount(dice, y)])
        return kind, [*at, "agreed", "pool.swap", who, a, f"i128:{give}", f"i128:{take}"], after.swap(sender, who, a, give, take), after
    if kind == "batch":                                         # transfers and payments from the other wallet: all of them or none
        calls, ok = [], True
        for _ in range(dice.randrange(4)):
            who, to, token = dice.choice(["self", "wallet", sender]), dice.choice(PEOPLE), dice.choice(["xlm", "coin"])
            n = dice.randrange(getattr(after, token)[who] // dice.choice([1, 3]) + 2)
            if who == "wallet": calls.append(f"[wallet,sym:,[{OWNER},hex:{SALT},{token},sym:transfer,[{to},i128:{n}]]]")
            else: calls.append(f"[{token},sym:transfer,[{who},{to},i128:{n}]]")
            ok = ok and (who != "wallet" or sender == OWNER) and after.transfer(token, sender, who, to, n, inside=who == "wallet")
        return kind, [*at, "agreed", "batch.", "[" + ",".join(calls) + "]"], ok, after
    if kind == "wallet":
        owner, to, n = dice.choice([OWNER, sender]), dice.choice(["self", *PEOPLE]), amount(dice, getattr(w, token)["wallet"])
        ok = owner == sender == OWNER and after.transfer(token, sender, "wallet", to, n, inside=True)
        return kind, [*at, "agreed", "wallet.", owner, f"hex:{SALT}", token, "sym:transfer", f"[{to},i128:{n}]"], ok, after
    odd = dice.choice(["u128:5", "u128:5", "u128:5", "u128:36028797018963968", "u32:5", "u64:5", "i64:5", "void", "sym:five", "bool:true", "hex:05", "xlm", "[i128:5]"])
    call = dice.choice([["coin.transfer", who, "acct:9", odd], ["coin.transfer", who, "acct:9", odd], ["safe.deposit", who, odd], ["pool.swap", who, "coin", "i128:900", odd], ["coin.transfer", odd, "acct:9", "i128:5"], ["vault.deposit", who, odd], ["vault.withdraw", who, odd], ["safe.deposit", odd, "i128:5"],
                        ["pool.swap", who, "xlm", odd, "i128:0"], ["pool.swap", who, "xlm", "i128:900", odd], ["pool.swap", who, odd if odd != "xlm" else "vault", "i128:5", "i128:0"],
                        ["pool.swap", odd, "xlm", "i128:5", "i128:0"], ["batch.", odd], ["batch.", f"[[xlm,sym:transfer,{odd}]]"], ["vault.__constructor", "void", "coin", "void"],
                        ["pool.__constructor", "xlm", "coin", who], ["coin.__constructor", who, "i128:5", "bool:true"], ["pool.__check_auth", "hex:00", "void", "[]"], ["self.__check_auth", "hex:00", "void", "[]"]])
    return kind, [*at, "agreed", *call], False, w.copy()


def parse(text):
    names = {**ACCOUNTS, **{a: n for n, a in re.findall(r"^name (\S+) (\S+)", text, re.M)}}
    def num(s):
        m = re.fullmatch(r"I128\(Int128Parts { hi: (-?\d+), lo: (\d+) }\)", s)
        return int(s) if s.isdigit() else (int(m[1]) << 64) + int(m[2]) if m else s
    for block in re.split(r"\n(?=(?:upload|create|invoke)\b)", text):
        head = block.split("\n")[0]
        if not head.startswith("invoke") or "simulation reports" in head or head.startswith("invoke permit"): continue
        got = {k: collections.Counter() for k in ("xlm", "coin", "vault", "safe")}
        for a, v in re.findall(r"^  has (?:Address\()?(\w+)\)? (.*)$", block, re.M): got["xlm"][names.get(a, a)] = num(v)
        for name, a, v in re.findall(r"^  state (coin|vault|safe) Address\((\w+)\) = (.*)$", block, re.M): got[name][names.get(a, a)] = num(v)
        yield head, "FAILED" not in head, got, re.findall(r"^  asks (.*)$", block, re.M), num(m[1]) if (m := re.search(r": ok (I128\(.*\))$", head)) else None


def host(files, supply, calls, *more):
    f = files
    def made(name, by, args):                                   # with its own constructor, or through the contract that turns into it
        return ["--also", f[name], "--with", f"{name}=build/{by}.wasm:code:{f[name]},{args}"] if "installed" in f[name] else ["--with", f"{name}={f[name]}:{args}"]
    return subprocess.run([HOST, "build/setup.wasm", "--also", "build/small.wasm", "--also", f["vault"], "--ctor", "code:build/small.wasm,source,void", "--xlm", str(10**7), "--rich", str(10**17), "--state",
                           *made("coin", "setup-any", f"source,i128:{supply},bool:true"), "--with", f"vault=build/setup.wasm:code:{f['vault']},xlm,void", "--with", f"safe=build/setup.wasm:code:{f['vault']},coin,void",
                           *made("pool", "setup-pool", "xlm,coin,source"), "--with", "wallet=build/wallet.wasm", "--with", f"batch={f['batch']}", *more, *[x for c in calls for x in ("--", *c)][1:]], capture_output=True, text=True)


def play(seed, files, steps=40):
    """One world and a list of random calls. Returns the first difference, if any, and how often each kind worked."""
    dice = random.Random(seed)
    supply = dice.choice([10**6, 10**12, SMALL - 1])
    w, seen = World(supply), collections.Counter()
    start = [("xlm", OWNER, "pool", dice.choice([10**4, 10**9, 10**15])), ("coin", OWNER, "pool", supply // dice.choice([2, 3, 100])), ("xlm", OWNER, "wallet", 10**6), ("coin", OWNER, "self", supply // 5)]
    w.xlm.update({**dict.fromkeys(PEOPLE, 10**17), "self": 10**7, OWNER: 10**17 - 10**7})
    plan = []
    for token, a, b, n in start:
        after = w.copy()
        plan.append(("start", [f"{token}.transfer", a, b, f"i128:{n}"], after.transfer(token, OWNER, a, b, n), after)); w = after
    for name, who, n in ("vault", "acct:8", 10**6), ("safe", OWNER, supply // 10):         # somebody's money, for others to try and take
        after = w.copy()
        plan.append(("start", ["@" + who[-1], "agreed", f"{name}.deposit", who, f"i128:{n}"], after.move(name, who, who, n), after)); w = after
    for _ in range(steps):
        kind, words, ok, after = step(dice, w)
        if ok: w = after
        plan.append((kind, words, ok, w))
    says = [(book, who) for book in ("coin", "vault", "safe") for who in ["self", "pool", "wallet", *PEOPLE]]
    r = host(files, supply, [p[1] for p in plan] + [[f"{book}.balance", who] for book, who in says])
    results = list(parse(r.stdout))
    if len(results) != len(plan) + len(says): return f"{len(results)} results for {len(plan)} calls: {r.stderr[:200]}", seen
    for (book, who), (head, worked, _, _, n) in zip(says, results[len(plan):]):
        if n != getattr(w, book)[who]: return f"{book}.balance {who} says {n}, but should say {getattr(w, book)[who]}", seen
    for (kind, words, ok, want), (head, worked, got, asked, _) in zip(plan, results):
        seen[kind, ok] += 1
        said = " ".join(words)
        if worked != ok and os.environ.get("SHOW"): print(" ".join(r.args), "\n", next(b for b in r.stdout.split("\ninvoke ") if b.startswith(head[7:])))
        if worked != ok: return f"{said}: {'worked' if worked else 'refused'}, but should not have been", seen
        for book in "xlm", "coin", "vault", "safe":
            a, b = ({k: v for k, v in x.items() if v != 0} for x in (got[book], getattr(want, book)))
            if a != b: return f"{said}: {book} is {a}, but should be {b}", seen
        call = words[words.index("agreed") + 1:] if ok and kind not in ("start", "batch") else None
        if call and f"{call[1]} {' '.join(call)}" not in asked: return f"{said}: only asked for {asked}", seen
    return None, seen


# A contract that anybody can make do anything, for its own money and with the wallets it owns.
ROBOT = """
use call d _ 3
use make l 3 3
use id l a 2
use allow a 3 1
use new v _ 0
use push v 6 2
use map m _ 0
use with m 0 3
use self x 7 0
pub "" = call
pub make hash salt = make self hash salt
pub fund token salt n = call token 'transfer (push (push (push new self) (id self salt)) n)
pub via salt c f args = call (id self salt) 14 (push (push (push (push (push new self) salt) c) f) args)
pub own c f args token pay sub = allow (push new (push (push new 'Contract) (with (with map 'context (with (with (with map 'args pay) 'contract token) 'fn_name 'transfer)) sub new))); call c f args
"""
W, R = f"hex:{SALT}", "hex:" + "09" * 32
def quantum(w): # The two wallets that a quantum computer cannot open do all of it too, also when somebody else sends it for them.
    return [(f"xlm.transfer source {w} i128:100000", 1), (f"coin.transfer source {w} i128:1000", 1), (f"token.mint source {w} i128:50", 1),
            (f"vault.deposit {w} i128:100", 1), (f"@8 vault.withdraw {w} i128:30", 1), (f"vault.withdraw {w} i128:71", 0), (f"@8 pool.swap {w} xlm i128:1000 i128:400", 1),
            (f"batch. [[pool,sym:swap,[{w},xlm,i128:1000,i128:400]],[safe,sym:deposit,[{w},i128:1800]]]", 1), (f"token.transfer {w} acct:9 i128:20", 1), (f"token.transfer {w} acct:9 i128:31", 0),
            (f"@8 signed. {w} [[token,sym:transfer,[{w},acct:9,i128:10]],[xlm,sym:transfer,[{w},acct:9,i128:7]]]", 1),
            (f"vault.balance {w}", 70), (f"safe.balance {w}", 1800), (f"coin.balance {w}", 0), (f"token.balance_of {w}", 20)]
PAYS = "[[xlm,sym:transfer,[acct:7,acct:9,i128:%d]],[coin,sym:transfer,[acct:7,acct:9,i128:3]]]"
USES = [ # who can use what, one after the other in one world: the call, and whether it works
    *[(f"xlm.transfer source {w} i128:100000", 1) for w in ("robot", "wallet", "self", "pool")], *[(f"coin.transfer source {w} i128:{n}", 1) for w, n in (("robot", 1000), ("wallet", 1000), ("self", 1000), ("pool", 50000))],
    # The small wallet does everything an account does.
    ("vault.deposit self i128:100", 1), ("vault.withdraw self i128:30", 1), ("pool.swap self xlm i128:1000 i128:400", 1), ("batch. [[pool,sym:swap,[self,xlm,i128:1000,i128:400]],[safe,sym:deposit,[self,i128:1800]]]", 1),
    # The other wallet only pays: a token that is called by somebody else asks it, and it cannot answer.
    (f"wallet. source {W} vault sym:withdraw [i128:0]", 1), (f"wallet. source {W} vault sym:deposit [i128:5]", 0), (f"wallet. source {W} pool sym:swap [xlm,i128:1000,i128:400]", 0),
    # Another contract calls the wallet of its owner, if the owner agrees, or owns a wallet itself.
    (f"batch. [[wallet,sym:,[source,{W},xlm,sym:transfer,[acct:9,i128:7]]]]", 1), (f"@8 batch. [[wallet,sym:,[acct:7,{W},xlm,sym:transfer,[acct:8,i128:7]]]]", 0),
    (f"robot.make code:build/wallet.wasm {R}", 1), (f"robot.fund xlm {R} i128:5000", 1), (f"robot.via {R} xlm sym:transfer [acct:9,i128:10]", 1), (f"robot.via {R} xlm sym:transfer [acct:9,i128:5000]", 0), (f"robot.via {R} vault sym:deposit [i128:5]", 0),
    # A contract with money of its own: it has to say beforehand that the vault or the pool may take it.
    ("robot. vault sym:deposit [robot,i128:50]", 0), ("robot.own vault sym:deposit [robot,i128:50] xlm [robot,vault,i128:50] sym:sub_invocations", 1), ("robot.own vault sym:deposit [robot,i128:50] xlm [robot,vault,i128:49] sym:sub_invocations", 0),
    ("robot. vault sym:withdraw [robot,i128:20]", 1), ("robot.own pool sym:swap [robot,xlm,i128:1000,i128:400] xlm [robot,pool,i128:1000] sym:sub_invocations", 1),
    # In a batch, a call can use what an earlier one brought. If one fails, none happened.
    ("@9 batch. [[pool,sym:swap,[acct:9,xlm,i128:1000,i128:400]],[safe,sym:deposit,[acct:9,i128:400]]]", 1), ("@8 batch. [[pool,sym:swap,[acct:8,xlm,i128:1000,i128:400]],[safe,sym:deposit,[acct:8,i128:401]]]", 0),
    ("vault.balance self", 70), ("vault.balance robot", 30), ("vault.balance acct:9", 0), ("safe.balance self", 1800), ("safe.balance acct:9", 400), ("coin.balance acct:8", 0), ("coin.balance robot", 1400), ("coin.balance pool", 50000 - 4 * 400),
    *quantum("hash"), *quantum("pq"),
    # And they can own what an account can own: here the small wallet, a pool and `account` belong to one of them. The sender alone is not enough.
    ("xlm.transfer source inner i128:1000", 1), ("@8 xlm.transfer inner acct:9 i128:400", 1), ("xlm.transfer source market i128:1000", 1), ("@8 xlm.transfer market acct:9 i128:1000", 1), ("xlm.transfer inner acct:9 i128:601", 0),
    ("xlm.transfer source outer i128:1000", 1), ("@8 xlm.transfer outer acct:9 i128:400", 1), ("xlm.transfer outer acct:9 i128:601", 0),
    # A signature for one swap, sent by somebody else: that swap, once, and nothing else.
    ("permit pool.swap acct:7 xlm i128:1000 i128:100", 1), ("@8 pool.swap acct:7 xlm i128:1000 i128:99", 0), ("@8 pool.swap acct:7 coin i128:1000 i128:100", 0),
    ("@8 pool.swap acct:7 xlm i128:1000 i128:100", 1), ("@8 pool.swap acct:7 xlm i128:1000 i128:100", 0),
    # The same with a list. For `batch` they sign each call by itself (a permit here carries the last), so it can be used alone.
    # For `batch-signed` they sign the list as it is.
    (f"permit batch. {PAYS % 7}", 1), ("@8 coin.transfer acct:7 acct:9 i128:3", 1),
    (f"permit signed. acct:7 {PAYS % 7}", 1), ("@8 coin.transfer acct:7 acct:9 i128:3", 0), ("@8 xlm.transfer acct:7 acct:9 i128:7", 0), ("@8 signed. acct:7 [[xlm,sym:transfer,[acct:7,acct:9,i128:7]]]", 0), (f"@8 signed. acct:7 {PAYS % 8}", 0),
    (f"@8 signed. acct:7 {PAYS % 7}", 1), (f"@8 signed. acct:7 {PAYS % 7}", 0),
]


@functools.lru_cache(None)
def salt(kind):
    """The wallet's, and its maker's with the account that created that."""
    a, b = subprocess.run(["build/pqsign", kind, "07" * 32], capture_output=True, text=True).stdout.strip().split(",")
    return a, hashlib.sha256(open(f"build/{kind}.wasm", "rb").read()).hexdigest() + "," + b


def uses(files, robot):
    signed = [c for c, _ in USES].index("permit pool.swap acct:7 xlm i128:1000 i128:100")
    calls = [c if i >= signed else re.sub(r"^(@\d )?", r"\1agreed ", c, count=1) for i, (c, _) in enumerate(USES)]
    r = host(files, 10**6, [c.split() for c in calls], "--also", "build/wallet.wasm", "--with", f"robot={robot}", "--with", "signed=build/batch-signed.wasm", "--with", "token=build/token.wasm:source",
             "--with", "inner=build/setup.wasm:code:build/small.wasm,hash,void", "--with", "market=build/pool.wasm:xlm,coin,hash", "--with", "outer=build/account.wasm:void,pq,void",
             *[x for k in ("hash", "pq") for x in ("--with", f"{k}-maker=build/{'pq' if k == 'pq' else 'maker'}.wasm#{salt(k)[1]}", "--with", f"{k}=build/{k}.wasm#{salt(k)[0]},{k}-maker", "--signs", f"{k}=tests/pqsign.sh {DIR} {k} {'07' * 32}")])
    results = list(parse(r.stdout))
    want = [u for u in USES if not u[0].startswith("permit")]
    if len(results) != len(want): return f"{len(results)} results for {len(want)} calls: {r.stderr[:300]}"
    for (c, n), (_, worked, _, _, value) in zip(want, results):
        if ".balance" in c and value != n: return f"{c} says {value}, but should say {n}"
        if ".balance" not in c and worked != bool(n): return f"{c}: {'worked' if worked else 'refused'}, but should not have been"


BROKEN = [ # contract, what to change, into what
    ("coin", "(auth from)", "(if (never 2) (auth from) 2)"), ("coin", "(one (auth from))", "(one (what from (push (push new from) n)))"), ("coin", "(less (+ (one (auth from)) (held from)) (+ n 1))", "(if (never 2) (less 1 1) (- (+ (one (auth from)) (held from)) (+ n 1)))"),
    ("coin", "(+ (held to) n) 11", "(+ (held to) n) 267"), ("coin", "pub balance = held", "pub balance who = 11"),
    ("vault", "(auth who)", "(if (never 2) (auth who) 2)"), ("vault", "(one (auth who))", "(one (what who (push new who)))"), ("vault", "4205837a 1", "4204837a 1"), ("vault", "4205837a 1", "420183420185420186 1"), ("vault", "(push new self) who) n)", "(push new self) who) 2827)"),
    ("vault", "who (- n 11)", "who n"), ("vault", "pub balance = held", "pub balance who = 11"), ("vault", "pub balance = held", "pub balance who = get who 1"),
    ("pool", "(auth who)", "(if (never 2) (auth who) 2)"), ("pool", "(auth who)", "(what who (push (push (push new who) a) give))"), ("pool", "= what (get 2 2) calls", "= if (never 2) (what (get 2 2) calls) 2"), ("pool", "self who take) take) 11)", "self who take) 11) 11)"), ("pool", "(+ take 1))", "take)"),
    ("pool", "(+ (- give (<< (>> give 16) 8)) 1)", "(+ give 1)"), ("pool", "(pay a who self give)", "(pay a who self 11)"), ("batch", "(then (rest (unless calls (len calls)))", "(then (rest (rest (unless calls (len calls))))"),
]


VARIANTS = [{"coin": "coin-strict"}, {"coin": "coin-checked"}, {"coin": "coin-installed", "pool": "pool-installed"}, {"coin": "bank", "vault": "bank"}]


def main():
    files = {}
    os.makedirs(DIR, exist_ok=True)
    source = {n: open(f"lang/wire/examples/{n}.wire").read() for n in ("coin", "vault", "pool", "batch")}
    def build(name, text, out):
        open(out + ".wire", "w").write(text)
        r = subprocess.run([BAREC, out + ".wire", out + ".wasm"], capture_output=True, text=True)
        if r.returncode: sys.exit(r.stdout + r.stderr)
        return out + ".wasm"
    files |= {n: build(n, t, f"{DIR}/{n}") for n, t in source.items()}
    given = dict(a.split("=") for a in sys.argv[1:])
    files |= given
    robot = build("robot", ROBOT, f"{DIR}/robot")
    seed, rounds = int(os.environ.get("SEED", 1)), int(os.environ.get("ROUNDS", 200))
    bad, seen = 0, collections.Counter()
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        for i, (wrong, kinds) in enumerate(pool.map(lambda i: play(seed * 10**6 + i, files), range(rounds))):
            seen += kinds
            if wrong and bad < 5: print(f"WRONG in world {seed * 10**6 + i}: {wrong}")
            bad += bool(wrong)
        print(", ".join(f"{k} {seen[k, True]}+{seen[k, False]}" for k in sorted({k for k, _ in seen})), "(worked + refused)")
        if wrong := uses(files, robot): print("WRONG:", wrong); bad += 1
        for other in VARIANTS if not given else []:
            f = files | {n: f"build/{v}.wasm" for n, v in other.items()}
            wrong = [w for w, _ in pool.map(lambda i: play(seed * 10**6 + i, f), range(24)) if w] + [w for w in [uses(f, robot)] if w]
            if wrong: print("WRONG:", " ".join(other.values()), wrong[0]); bad += 1
        if not given:
            for i, (name, a, b) in enumerate(BROKEN):
                assert source[name].count(a) == 1, (name, a)
                text = source[name].replace(a, b)
                if "auth" in a and "auth" not in b: text = text.replace("use auth a 0 1", "use what a _ 2" if name != "pool" else "")
                more = "test never 1a4100 1\n" * ("never" in b) + "use new v _ 0\nuse push v 6 2\n" * ("(push " in b and name == "coin")
                f = files | {name: build(name, more + text, f"{DIR}/broken{i}")}
                if not any(wrong for wrong, _ in pool.map(lambda i: play(seed * 10**6 + i, f), range(24))) and not uses(f, robot): print(f"NOT NOTICED: {name}: {a} -> {b}"); bad += 1
    print(" ".join(f"{n} {os.path.getsize(files[n])}" for n in ("coin", "vault", "pool", "batch")), "bytes")
    print(f"{rounds} worlds, {sum(seen.values())} calls{'' if given else f', {len(BROKEN)} broken contracts noticed, {len(VARIANTS)} sets of variants'}, {len(USES)} uses: all passed" if not bad else "FAILED")
    sys.exit(bool(bad))


main()
