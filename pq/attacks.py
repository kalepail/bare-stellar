#!/usr/bin/env python3
"""Attacks the wallet, its maker and the examples in Stellar's own contract host (tests/hostcheck), and says how large they are and what they cost.

attacks.py [NAME...] [bytes|deep] [-v]

NAME   pq, smallest, whole-key or nothing-stored. All four if there is none. Some seconds each, and half a minute for pq
bytes  then every byte of the code is changed, one more and one less: is it noticed? A minute and a half for each
deep   20 times as many random tries. SEED=n for other keys and other dice
-v     what the host said about the first thing that is wrong

Everything here signs with src/mldsa.c, and for pq OpenSSL does once. Whether pq.c itself signs the same way is for test.py.
"""
import concurrent.futures, ctypes, functools, hashlib, itertools, os, random, re, shutil, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
HOST, BUILD, SEED = f"{ROOT}/tests/hostcheck/target/release/hostcheck", os.environ.get("ATTACKS", f"{ROOT}/build/attacks"), os.environ.get("SEED", "1")
def run(*a, **k): return subprocess.run(a, capture_output=True, text=True, **k)
def sha256(b): return hashlib.sha256(b).digest()
def wat2wasm(wat, wasm): subprocess.run(["wat2wasm", wat, "-o", wasm], check=True)


# ---- values, as Stellar writes them ------------------------------------------------------------------------------------
def n4(n): return (n % 2**32).to_bytes(4, "big")
def pad(b): return b + bytes(-len(b) % 4)
false, true, void = n4(0) + n4(0), n4(0) + n4(1), n4(1)                          # in a contract: 0, 1, 2
def u32(n): return n4(3) + n4(n)
def i128(n): return n4(10) + n.to_bytes(16, "big")
def raw(b): return n4(13) + n4(len(b)) + pad(b)                                  # bytes
def symbol(s): return n4(15) + n4(len(s)) + pad(s.encode())
def contract(k): return n4(18) + n4(1) + k                                       # an address
def account(k): return n4(18) + n4(0) + n4(0) + k
def numbered(kind, k, n): return n4(18) + n4(kind) + n.to_bytes(8, "big") + k     # with a number: 2 for an account, 5 for a contract
def vec(*v): return n4(16) + n4(1) + n4(len(v)) + b"".join(v)
def table(*kv): return n4(17) + n4(1) + n4(len(kv)) + b"".join(k + v for k, v in kv)   # a map. The keys have to be in order: false, true, void, u32, ...
def split(v):
    """The parts of a vector or a map, and how to put others in their places. Any other value is its own only part."""
    def end(at):
        kind, at = int.from_bytes(v[at:at + 4], "big"), at + 4
        if kind in (0, 1, 3): return at + (0 if kind == 1 else 4)
        if kind in (13, 14, 15): n = int.from_bytes(v[at:at + 4], "big"); return at + 4 + n + -n % 4
        if kind == 18: return at + (36 if v[at + 3] == 1 else 40)
        n, at = int.from_bytes(v[at + 4:at + 8], "big") * (kind - 15), at + 8     # 16 a vector, 17 a map
        for _ in range(n): at = end(at)
        return at
    if v[3] not in (16, 17): return [v], lambda p: p[0]
    parts, at = [], 12
    while at < len(v): e = end(at); parts.append(v[at:e]); at = e
    return (parts, lambda p: vec(*p)) if v[3] == 16 else (parts[1::2], lambda p: table(*zip(parts[::2], p)))
def leaves(v):
    """All the values in a value, and how to put others in their places."""
    parts, join = split(v)
    if parts == [v]: return [v], lambda p: p[0]
    inner = [leaves(p) for p in parts]
    def build(p):
        out, at = [], 0
        for l, j in inner: out.append(j(p[at:at + len(l)])); at += len(l)
        return join(out)
    return [x for l, _ in inner for x in l], build
def say(v): return "val:" + v.hex()
NET, ACCOUNT, OTHER = sha256(b"hostcheck"), bytes([6]) * 32, bytes([5]) * 32      # ACCOUNT creates the makers and pays, OTHER creates contracts of its own
def contract_id(by, salt): return sha256(n4(8) + NET + n4(0) + by[4:] + salt)     # by: an address as a value


# ---- the wallets: what each one is given ---------------------------------------------------------------------------------
class Pq:
    """constructor: what it gets for a first key. given: what it looks at, for s.payload. replace: function and arguments of the call after which s.next counts, and s.key does not"""
    wat, maker = "pq.wat", "maker.wat"
    def keys(*k): return table(*[(raw(h), raw(b"")) for h in sorted(map(sha256, k))])
    def constructor(first): return [void, Pq.keys(first), void]
    def given(s): return table((false, raw(s.sign(s.payload))), (void, raw(s.key)))
    def replace(s): return "", [Pq.keys(s.next)]
class Smallest:
    wat, maker, replace = "examples/smallest.wat", "maker.wat", None
    def constructor(first): return [void, raw(first), void]
    def given(s): return raw(s.sign(s.payload, s.payload))
class WholeKey(Smallest):
    wat = "examples/whole-key.wat"
    def replace(s): return "", [raw(s.next)]
class NothingStored:
    wat, maker, replace = "examples/nothing-stored.wat", None, None              # makes its own
    def constructor(first): return []
    def given(s): return table((false, raw(s.sign(s.payload, s.payload))), (true, s.creator), (void, raw(s.key)))
WALLETS = {"pq": Pq, "smallest": Smallest, "whole-key": WholeKey, "nothing-stored": NothingStored}

SIGNER = f"{BUILD}/signer"                                                       # src/mldsa.c as a library
def signer():
    code = '''#define TESTING
#include "%s/src/core.c"
__attribute__((visibility("default"))) void ml_public(u8 *out, const u8 *seed) { static mldsa_key k; mldsa_from_seed(&k, seed); copy(out, k.pub, sizeof k.pub); }
__attribute__((visibility("default"))) void ml_sign(u8 *sig, const u8 *seed, const u8 *m, usize n, const u8 *c, usize l) {
    static mldsa_key k; static u8 msg[2 + 255 + 8192]; const u8 random[32] = {0};
    mldsa_from_seed(&k, seed); msg[0] = 0; msg[1] = (u8)l; copy(msg + 2, c, l); copy(msg + 2 + l, m, n);
    mldsa_sign(sig, &k, msg, 2 + l + n, random);
}
__attribute__((visibility("default"))) int ml_verify(const u8 *sig, const u8 *pub, const u8 *m) { u8 msg[34] = {0, 0}; copy(msg + 2, m, 32); return mldsa_verify(sig, pub, msg, 34); } // 32 bytes, no context
''' % ROOT
    os.makedirs(BUILD, exist_ok=True)
    subprocess.run("clang -x c -std=c11 -O2 -ffreestanding -nostdinc -fno-stack-protector -Wno-unused-function -fPIC -shared -o".split() + [f"{SIGNER}.{os.getpid()}", "-"], input=code, text=True, check=True)
    os.replace(f"{SIGNER}.{os.getpid()}", SIGNER)
@functools.lru_cache(None)
def library():
    l = ctypes.PyDLL(SIGNER)                                                     # not CDLL, which lets several threads in at once
    l.ml_sign.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_size_t]
    return l
def seed(n): return sha256(f"{SEED} {n}".encode())
@functools.lru_cache(None)
def public(s): b = ctypes.create_string_buffer(1952); library().ml_public(b, s); return b.raw
class Asked:
    """payload: the 32 bytes to agree to. key: the public key that signs. next: the one that has to count afterwards. creator: who created the wallet, an address as a value"""
    def __init__(s, now, after, creator, payload): s.seed, s.key, s.next, s.creator, s.payload = now, public(now), public(after), creator, payload
    def sign(s, message, context=b""):
        b = ctypes.create_string_buffer(3309); library().ml_sign(b, s.seed, message, len(message), context, len(context)); return b.raw


# ---- who the host asks for a signature: this file, once for each -----------------------------------------------------------
TRIES = int(os.environ.get("TRIES", 1500))
def answer(name, dir_, now, first, creator, me, *rest):
    """What the owner gives. With `craft`, everything that somebody without the key could give instead, a line each."""
    how, now, first, creator, me, payload = WALLETS[name], *map(bytes.fromhex, (now, first, creator, me, rest[-1]))
    asked = lambda k, p=payload: Asked(k, k, creator, p)
    if rest[0] != "craft": return [how.given(asked(now))]
    # What they can sign themselves, what is public, and what the owner signed for something else.
    thief = seed("thief")
    mine, old = how.given(asked(thief)), how.given(asked(now, sha256(b"something else")))
    (parts, build), theirs, first = leaves(mine), leaves(old)[0], public(first)
    wasm = open(f"{dir_}/wallet.wasm", "rb").read()
    pool = [*parts, *theirs, raw(first), raw(public(now)), raw(public(thief)), raw(sha256(first)), raw(sha256(public(now))), raw(sha256(public(thief))), raw(wasm), raw(sha256(wasm)), raw(payload), raw(b""), raw(bytes(32)),
            creator, contract(me), account(ACCOUNT), account(OTHER), void, false, true, u32(0), u32(1), vec(), table()]
    pool, dice = list(dict.fromkeys(pool)), random.Random(payload)
    all_ = [mine, old, *pool, vec(*parts), vec(mine), table((false, mine)), table((void, mine))]
    all_ += [build(list(p)) for p in (itertools.product(pool, repeat=len(parts)) if len(pool) ** len(parts) <= TRIES else [[dice.choice(pool) if dice.random() < .6 else p for p in parts] for _ in range(TRIES)])]
    for keep in range(len(parts)):                                               # some parts missing, or twice
        for some in itertools.combinations(range(len(parts)), keep): all_.append(vec(*[parts[i] for i in some])); all_.append(table(*[((false, true, void)[i % 3], parts[i]) for i in some]))
    if mine[3] == 17:                                                            # maps with more in them than the wallet asks for, or the same under other names, and good signatures by a thief
        places = [false, true, void, u32(0), u32(1), raw(b""), *map(raw, sorted({sha256(first), sha256(public(now)), sha256(public(thief))}))]     # in order and each once, or the map is not valid
        crowd = sorted((seed(f"thief {i}") for i in range(16)), key=lambda k: sha256(public(k)))
        for t in map(asked, (crowd[0], crowd[-1])):                              # a comparison of hashes can say 1 or -1, so one thief on each side
            h = sha256(t.key)
            for message, context, named in ((payload, h, raw(h)), (payload, payload, raw(payload)), (t.key, payload, raw(t.key)), (payload, b"", raw(b"")), (payload, Pq.keys(t.key), Pq.keys(t.key)), (h, payload, raw(h))):
                sig = raw(t.sign(message, context))
                for at, of in itertools.permutations(places, 2):                 # the signature here, the key there, and something else everywhere else
                    for both in [at] + [p for p in places[:5] if p not in (at, of)]: all_.append(table(*[(p, sig if p in (at, both) else raw(t.key) if p == of else named) for p in places]))
    return list(dict.fromkeys(all_))
def another(kind, now, *rest):
    """A signature by one key of pq, made in some way."""
    payload, now = bytes.fromhex(rest[-1]), bytes.fromhex(now)
    s = Asked(now, now, b"", payload)
    if kind == "openssl":                                                        # somebody else's program, that knows nothing of ours
        with tempfile.TemporaryDirectory() as t:
            open(f"{t}/m", "wb").write(payload)
            subprocess.run([OPENSSL, "genpkey", "-algorithm", "ML-DSA-65", "-pkeyopt", f"hexseed:{now.hex()}", "-out", f"{t}/k"], check=True, capture_output=True)
            subprocess.run([OPENSSL, "pkeyutl", "-sign", "-rawin", "-inkey", f"{t}/k", "-in", f"{t}/m", "-out", f"{t}/s"], check=True, capture_output=True)
            sig = open(f"{t}/s", "rb").read()
    else: sig = s.sign(payload, {"right": b"", "payload": payload, "name": sha256(s.key)}[kind])
    return [table((false, raw(sig)), (void, raw(s.key)))]
OPENSSL = next((t for t in (os.environ.get("OPENSSL"), shutil.which("openssl"), "/opt/homebrew/opt/openssl@3/bin/openssl") if t and "ML-DSA-65" in run(t, "list", "-signature-algorithms").stdout), None)
ASK = f"{sys.executable} -I {os.path.abspath(__file__)}"


# ---- the attacks -------------------------------------------------------------------------------------------------------
PAY = "xlm.transfer W acct:9 i128:"
def pay(n, how="agreed"): return ["--", *f"{how} {PAY}{n}".split()]
def words(s): return ["--", *s.split()]
class World:
    """The contracts of one test: M the maker, W the wallet of the first key, made by M for a stranger, and V, made by an account, another one with the same key."""
    def __init__(s, name, d, first=None):
        s.name, s.d, s.how, s.first, s.wrong, s.why = name, d, WALLETS[name], first or seed("owner"), None, ""
        s.wasm, key = open(f"{d}/wallet.wasm", "rb").read(), public(s.first)
        s.code, args, own = sha256(s.wasm), s.how.constructor(key), not s.how.maker
        mfile = f"{d}/wallet.wasm" if own else f"{d}/maker.wasm"
        msalt = s.code if own else sha256(open(mfile, "rb").read())
        s.M = contract_id(account(ACCOUNT), msalt); s.creator = contract(s.M)
        s.salt = sha256(key) if own else sha256(vec(*args) + s.code)
        s.made = lambda code, first: [account(ACCOUNT), raw(code), raw(sha256(first))] if own else [s.creator, raw(code), vec(*s.how.constructor(first)), void]
        s.make = ["M.", *map(say, s.made(s.code, key))]
        s.W, s.V = contract_id(s.creator, s.salt), contract_id(account(OTHER), s.salt)
        s.options = ["--xlm", "0", "--state", "--with", f"M={mfile}#{msalt.hex()},{ACCOUNT.hex()}", "--name", f"W={s.W.hex()}",
                     "--with", f"V={d}/wallet.wasm#{s.salt.hex()},{OTHER.hex()}" + (":" + ",".join(map(say, args)) if args else "")]
        s.begin = ["--", "@9", *s.make, *[x for c in "WVM" for x in words(f"xlm.transfer source {c} i128:1000000")]]
    def signer(s, now, who="W"):
        return ["--", "signs", f"{who}={ASK} answer {s.name} {s.d} {now.hex()} {s.first.hex()} {(account(OTHER) if who == 'V' else s.creator).hex()} {getattr(s, who).hex()}"]
    def host(s, *calls, options=(), begin=True):
        """Whether each call worked."""
        r = run(HOST, f"{BUILD}/other.wasm", *s.options, *options, *(s.begin if begin else []), *calls)
        s.text, out = r.stdout + r.stderr, []
        for l in re.findall(r"^invoke .*", r.stdout, re.M):
            if " hold " in l or "simulation reports" in l: continue
            out.append(": ok" in l or (" accepted" in l and " 0 of them" in l and "REFUSED" not in l) or " 0 changed the wallet" in l)
        n = s.begin.count("--") if begin else 0
        return out[n:] if all(out[:n]) else ["could not be set up"]
    def want(s, what, results, *calls, **k):
        """Nothing more is tried after the first thing that is wrong."""
        if s.wrong: return
        got = s.host(*calls, **k)
        if got != results: s.wrong, s.why = f"{what}: wanted {results}, got {got}", s.text
def functions(*files): return list(dict.fromkeys(n or '""' for f in files for n in re.findall(r'func\[\d+\].*? -> "(.*)"', run("wasm-objdump", "-x", "-j", "Export", f).stdout) if not n.startswith("__")))

def attack(name, d, light=False):
    """What every wallet has to stand. light: enough to notice a changed byte."""
    w = World(name, d); a, b, c, x = w.first, seed("second"), seed("third"), seed("thief")
    want, many, me = w.want, 1 if light else int(os.environ.get("DEEP", 1)), w.signer(w.first)
    want("the owner pays", [True] * 3, *me, *pay(1), *pay(2), *pay(3))
    want("damaged signatures", [True], *me, *pay(4, f"fuzz {40 if light else 250 * many}"))
    want("put together by somebody else", [True], *me, *pay(4, "tries"))
    # What a signature is good for: this call, from this wallet, once, until it ends. V is another wallet of the same key.
    want("replays", [False] * 5 + [True] + [False] * 3, *me, *pay(7, "hold"), *pay(8, "again"), *words("again xlm.transfer W acct:8 i128:7"), *words("again xlm.approve W acct:9 i128:7 1050"),
         *words("again:V xlm.transfer W acct:9 i128:7"), *words("again:V xlm.transfer V acct:9 i128:7"), *pay(7, "@8 again"), *pay(7, "again"), *pay(7, "@8 again"), *words("W.__check_auth hex:" + "00" * 32 + " [] []"))
    want("too late", [False], *me, *pay(7, "hold"), *words("later 200"), *pay(7, "again"))
    for o in b, x: want("somebody else's key", [False], *w.signer(o), *pay(5))
    # Anybody calls anything, with values that mean something here, and with calls that are nearly right.
    pool = ",".join(map(say, dict.fromkeys([raw(public(x)), raw(sha256(public(x))), raw(public(a)), raw(sha256(public(a))), Pq.keys(public(x)), raw(w.code), raw(bytes(32)), void, false, true, u32(0), u32(1), vec(raw(public(x))),
           vec(raw(sha256(public(x)))), vec(raw(public(a))), vec(raw(sha256(public(a)))), account(ACCOUNT), account(bytes([9]) * 32), contract(w.W), w.creator, contract(w.V), symbol("transfer")])))
    right = ["|".join(w.make)]
    if w.how.replace: f, args = w.how.replace(Asked(x, x, w.creator, b"")); right += ["|".join([f"{n}.{f}", *map(say, args)]) for n in "WM"]
    called = ",".join(functions(f"{d}/wallet.wasm", *[f"{d}/maker.wasm"] * bool(w.how.maker)))
    for names in "W,V,M", "V,M,W", "M,W,V": want(f"strangers who call anything, against {names[0]}", [True], "--", "strangers", str(300 if light else 3000 * many), names, called, pool, *right)
    if w.how.replace:
        def new(key, now=a, how="agreed"): f, args = w.how.replace(Asked(now, key, w.creator, b"")); return [*w.signer(now), "--", *how.split(), f"W.{f}", *map(say, args)]
        def by(key): return w.signer(key)
        only = len(w.signer(a))                                                  # without saying who signs
        want("another key", [True, False, True, True, False, True, True, False], *new(b), *by(a), *pay(1), *by(b), *pay(2), *new(c, b), *by(b), *pay(3), *by(c), *pay(4), *new(a, c), *by(c), *pay(5))
        want("another key, by somebody else", [False, False, False, True], *new(x, x), *new(x, x, "@9"), *new(x, x, ""), *by(a), *pay(1))
        want("another key, put together", [True, True], *new(b, a, "tries"), *by(a), *pay(1))
        want("another key, signed once and sent twice", [True, True, False, True], *new(b, a, "hold"), *new(b, a, "again")[only:], *new(a, b), *new(b, a, "again")[only:], *by(a), *pay(1))
        want("what a key that is gone agreed to", [True, False, True], *me, *pay(7, "hold"), *new(b), *by(a), *pay(7, "again"), *by(b), *pay(8))
    # The maker: this wallet once, nothing else there, and nothing in its own name.
    want("the maker makes it once", [False], "--", "@8", *w.make)
    w.host(); state = re.findall(r"  entry W (\w+)", w.text)
    w.host("--", "strangers", str(300 if light else 6000 * many), "W,M", called, pool, *right, begin=False)
    if not w.wrong and (not state or "invoke strangers" not in w.text or any(l != state[-1] for l in re.findall(r"  CHANGED to (\w+) by .*", w.text))): w.wrong, w.why = "somebody can create the wallet with something else in it", w.text
    want("the maker makes nothing else there", [False, True], "--", "M.", *[say(v.replace(w.code, sha256(open(f"{BUILD}/other.wasm", "rb").read()))) for v in w.made(w.code, public(b))], "--", "M.", *map(say, w.made(w.code, public(b))))
    for k in a, x: want("the maker agrees to nothing", [False, True], *w.signer(k, "M"), *words("agreed xlm.transfer M acct:9 i128:1"), *words("tries xlm.transfer M acct:9 i128:1"))
    return w

def several(d):
    """pq has a map of keys, and a call that puts another map in its place."""
    w = World("pq", d); want, T, F = w.want, True, False
    a, b, x, many = w.first, seed("second"), seed("thief"), [seed(f"many {i}") for i in range(40)]
    keys = lambda *k: Pq.keys(*map(public, k))
    def by(k, kind="right", who="W"): return ["--", "signs", f"{who}={ASK} another {kind} {k.hex()}"]
    def new(m, how="agreed"): return ["--", *how.split(), "W.", say(m)]
    more = words("xlm.transfer source W i128:1000000")
    want("two keys: both pay, a third does not", [T, T, T, F], *by(a), *new(keys(a, b)), *pay(1), *by(b), *pay(2), *by(x), *pay(3))
    want("the second takes the first away", [T, T, F, F, T], *by(a), *new(keys(a, b)), *by(b), *new(keys(b)), *by(a), *pay(1), *new(keys(a)), *by(b), *pay(2))
    want("forty keys, and one of them ends it", [T] * 5 + [F], *by(a), *new(keys(*many)), *by(many[0]), *pay(1), *by(many[17]), *pay(2), *by(many[39]), *pay(3), *new(keys(a)), *pay(4))
    want("a payment held back brings no key back", [T, T, F, T, F, T], *by(a), *new(keys(a, b)), *pay(7, "hold"), *new(keys(a)), *by(b), *pay(1), *by(a), *pay(7, "again"), *by(b), *pay(2), *by(a), *pay(3))
    want("a payment held back by a key that was taken off", [T, T, F, T], *by(a), *new(keys(a, b)), *by(b), *pay(7, "hold"), *by(a), *new(keys(a)), *pay(7, "again"), *pay(1))
    want("a payment that fails and is sent again changes no key", [T, T, F] + [T] * 4, *by(a), *new(keys(a, b)), *pay(900000, "hold"), *pay(200000), *pay(900000, "again"), *more, *pay(900000, "again"), *pay(2), *by(b), *pay(3))
    want("signed for other keys", [F, T], *by(a), *new(keys(b), "hold"), *new(keys(x), "again"), *pay(1))
    want("what was signed for a payment used for keys, and the other way round", [F, F, T], *by(a), *pay(7, "hold"), *new(keys(x), "again"), *new(keys(a), "hold"), *pay(7, "again"), *pay(1))
    for kind in "payload", "name": want(f"another context, the {kind}: refused, and nothing is lost", [F, F, T], *by(a, kind), *pay(1), *new(keys(b)), *by(a), *pay(2))
    want("another wallet of the same key does not change with it", [T, F, T], *by(a), *by(a, who="V"), *new(keys(b)), *pay(1), *words("agreed xlm.transfer V acct:9 i128:1"))
    want("the constructor cannot be called", [F, T], *by(a), "--", "agreed", "W.__constructor", "void", say(keys(x)), "void", *pay(1))
    if OPENSSL: want("OpenSSL pays, names another key, and that one pays", [T, T, T, F], *by(a, "openssl"), *pay(1), *new(keys(b)), *by(b, "openssl"), *pay(2), *by(a, "openssl"), *pay(3))
    return w

EVIL = { # contracts whose constructor is a function of the host, which they can also call later
    "create": ("l", "e", 4), "agree": ("a", "0", 1), "call": ("d", "_", 3)}
def evil(d):
    """The maker creates any contract for anybody. Here are some whose constructors are after its name, its money, or somebody's address."""
    w = World("pq", d); want, me = w.want, w.signer(w.first); right, nine = ["--", *w.make], account(bytes([9]) * 32)
    H = {n: sha256(open(f"{BUILD}/{n}.wasm", "rb").read()) for n in EVIL}
    also = [y for n in EVIL for y in ("--also", f"{BUILD}/{n}.wasm")]
    M, XLM, move = w.creator, contract(sha256(n4(8) + NET + n4(1) + n4(0))), [symbol("transfer"), vec(w.creator, nine, i128(5))]
    thief, owner = Pq.constructor(public(seed("thief"))), Pq.constructor(public(w.first))
    def make(code, args, how="", by=M): return ["--", *how.split(), "M.", *map(say, [by, raw(code), vec(*args), void])]
    money = words("xlm.transfer source W i128:1000000") + words("xlm.transfer source M i128:1000000")
    def first(what, results, *calls, options=()): want(what, results, *calls, options=[*also, *options], begin=False)
    for how in "", "@9", "agreed":                                               # sent by the maker's account, by somebody else, and by the account with everybody's agreement
        for what, args in ("the thief's wallet", [M, raw(w.code), raw(w.salt), vec(*thief)]), ("other code", [M, raw(H["agree"]), raw(w.salt), vec(nine)]):
            first(f"a constructor that creates {what} at the owner's address {how}", [False] + [True] * 4, *make(H["create"], args, how), *right, *money, *me, *pay(1))
        first(f"a constructor that asks whether the maker agrees {how}", [False], *make(H["agree"], [M], how))
        first(f"a constructor that takes the maker's money {how}", [True, True, False], *money, *make(H["call"], [XLM, *move], how))
        first(f"a constructor that calls the maker again {how}", [False], *make(H["call"], [M, symbol(""), vec(M, raw(w.code), vec(*owner), void)], how))
    E = contract_id(M, sha256(vec(nine) + H["agree"]))
    F = ["--with", f"F={BUILD}/later.wasm#{'01' * 32},{ACCOUNT.hex()}", "--name", f"E={E.hex()}"]
    first("a contract that the maker made, after the maker's money", [True, True, True, False], *money, *make(H["agree"], [nine], "@9 agreed"), "--", "E.go", *map(say, [XLM, *move]), options=F)
    for how in [], ["agreed"]: first("a contract that creates in the maker's name", [False, True], "--", *how, "F.go", *map(say, [M, raw(w.code), raw(w.salt), vec(*thief)]), *right, options=F)
    first("in somebody else's name without them", [False], *make(w.code, owner, "", account(OTHER)))
    first("in the sender's own name, who agrees: another address", [True, True], *make(w.code, owner, "@9 agreed", nine), *right)
    return w

def numbers(name, d):
    w = World(name, d)
    fee = lambda label: next(tuple(map(int, m)) for m in re.findall(re.escape(label) + r"[^\n]*: ok.*?\n  cpu (\d+).*?\n  fee (\d+) stroops, \d+ of it rent, transaction (\d+) bytes", w.text, re.S))
    w.host(*w.signer(w.first), *pay(5)); made, paid = fee("invoke @9 M."), fee("invoke agreed xlm.transfer W")
    entry = int(re.findall(r"  entry W \w+ (\d+) bytes", w.text)[-1])
    r = {"bytes": len(w.wasm), "on the ledger for each": entry, "creating": made[1], "paying": paid[1], "instructions": paid[0], "transaction": paid[2]}
    if w.how.replace: f, args = w.how.replace(Asked(w.first, seed("second"), w.creator, b"")); w.host(*w.signer(w.first), "--", "agreed", f"W.{f}", *map(say, args)); r["another key"] = fee("invoke agreed W.")[1]
    r["its rent for a year"] = -(-entry * 1000 * 17280 * 365 // (1024 * 1215))
    return ", ".join(f"{k} {v:,}" for k, v in r.items())


# ---- everything --------------------------------------------------------------------------------------------------------
def prepare(names):
    signer()
    wat2wasm(f"{HERE}/examples/nothing-stored.wat", f"{BUILD}/other.wasm")
    open(f"{BUILD}/other.wasm", "ab").write(bytes([0, 2, 1, 121]))               # other code than that of any wallet here, and without a constructor, which the host needs
    for n, (module, function, count) in [*EVIL.items(), ("later", ("l", "e", 4))]:
        wat = f'''(module (import "{module}" "{function}" (func $f (param{" i64" * count}) (result i64)))
          {"" if n == "later" else '(export "__constructor" (func $f))'} (export "go" (func {"$g" if n == "agree" else "$f"}))
          (@custom "contractenvmetav0" "\\00\\00\\00\\00\\00\\00\\00\\1e\\00\\00\\00\\00"))'''
        if n == "agree": wat = wat.replace("(module ", '(module (import "d" "_" (func $g (param i64 i64 i64) (result i64))) ')
        open(f"{BUILD}/{n}.wat", "w").write(wat); wat2wasm(f"{BUILD}/{n}.wat", f"{BUILD}/{n}.wasm")
    for n in names:
        d = f"{BUILD}/{n}"; shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
        wat2wasm(f"{HERE}/{WALLETS[n].wat}", f"{d}/wallet.wasm")
        if WALLETS[n].maker: wat2wasm(f"{HERE}/{WALLETS[n].maker}", f"{d}/maker.wasm")
def changed(name, which):
    """Those bytes of the code that can be one more or one less without anybody noticing."""
    d = f"{BUILD}/{name}"; code = open(f"{d}/{which}.wasm", "rb").read()
    def job(k):
        i, by = k; e = f"{d}/{which}{i}{by}"; os.makedirs(e)
        for n in os.listdir(d):
            if n.endswith(".wasm"): shutil.copy(f"{d}/{n}", e)
        open(f"{e}/{which}.wasm", "wb").write(code[:i] + bytes([(code[i] + by) % 256]) + code[i + 1:])
        try: noticed = bool(attack(name, e, True).wrong)
        except ValueError: noticed = False                                       # this file could not cope, so nothing is known
        shutil.rmtree(e); return noticed
    all_ = [(i, by) for i in range(len(code)) for by in (1, -1)]
    os.environ["TRIES"] = "200"
    with concurrent.futures.ThreadPoolExecutor(8) as pool: got = list(pool.map(job, all_))
    return len(all_), [f"{which} {i}{'+' if by > 0 else '-'}" for (i, by), ok in zip(all_, got) if not ok]
def main():
    a = sys.argv[1:]
    names, ok = [n for n in WALLETS if n in a] or list(WALLETS), True
    if set(a) - set(WALLETS) - {"bytes", "deep", "-v"}: sys.exit(__doc__)
    if "deep" in a: os.environ["DEEP"], os.environ["TRIES"] = "20", "30000"
    prepare(names)
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        jobs = [(n, [pool.submit(attack, n, f"{BUILD}/{n}")] + [pool.submit(f, f"{BUILD}/pq") for f in (several, evil) if n == "pq"]) for n in names]
        for n, parts in jobs:
            wrong = [w for w in (p.result() for p in parts) if w.wrong]
            for w in wrong: print(f"  WRONG {n}: {w.wrong}" + (f"\n{w.why[-3000:]}" if "-v" in a else ""))
            if not wrong: print(f"  {n}: every attack is refused. {numbers(n, f'{BUILD}/{n}')}", flush=True)
            ok &= not wrong
    if "bytes" in a and ok:
        for n in names:
            total, missed = changed(n, "wallet")
            print(f"  {n}: {total} changes to the bytes, " + (f"NOT NOTICED: {' '.join(missed)}" if missed else "all noticed"), flush=True); ok &= not missed
    if "pq" in names and not OPENSSL: print("  no OpenSSL that knows ML-DSA, so that was not tried")
    return ok
if __name__ == "__main__":
    if sys.argv[1:2] == ["answer"]: print("\n".join(v.hex() for v in answer(*sys.argv[2:])))
    elif sys.argv[1:2] == ["another"]: print(another(*sys.argv[2:])[0].hex())
    else: ok = main(); print("all passed" if ok else "FAILED"); sys.exit(not ok)
