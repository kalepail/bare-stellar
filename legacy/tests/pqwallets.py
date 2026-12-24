#!/usr/bin/env python3
"""The wallets, lang/wire/pq.wire and hash.wire, and maker.wire, in Stellar's own contract host.

Who gets in: the owner, with bare's signatures and with OpenSSL's. Who does not: anybody with a damaged signature, with another key, with one that was used
before or meant for something else, or with things put together differently. Then every byte of the contracts is changed, one at a time, to see that something here notices. About a minute.
SEED=N, DAMAGED=N   pqwallets.py FILE.wasm KIND tests another contract. MADE=1: created by its maker, not by an account
"""
import concurrent.futures, hashlib, os, random, re, shutil, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)
HOST, DIR = os.environ.get("HOSTCHECK", "tests/hostcheck/target/release/hostcheck"), "build/pqwallets"
OPENSSL = next((t for t in (os.environ.get("OPENSSL"), "/opt/homebrew/opt/openssl@3/bin/openssl", shutil.which("openssl")) if t and b"ML-DSA-65" in subprocess.run([t, "list", "-signature-algorithms"], capture_output=True).stdout), None)
ACCOUNT = "05" * 32                                                        # creates wallets whose code has no maker


def u32(n): return n.to_bytes(4, "big")
def blob(b): return u32(13) + u32(len(b)) + b + bytes(-len(b) % 4)
def address(key): return u32(18) + u32(0) + u32(0) + key
def vec(*v): return u32(16) + u32(1) + u32(len(v)) + b"".join(v)


def given_pq(pub, by, sig):                                                  # what pq.wire is given: a map from false, true and void
    return u32(17) + u32(1) + u32(3) + u32(0) + u32(0) + blob(pub) + u32(0) + u32(1) + by + u32(1) + blob(sig)


# What somebody could give pq.wire instead. The first two have to work, or the rest would prove nothing.
CRAFTED = ["the owner's", "with an entry more", "a key whose wallet has a higher address", "a key whose wallet has a lower address", "a key as the creator", "entries in another order", "two keys",
           "two creators", "no signature", "no creator", "no key", "nothing", "a list", "void", "only the signature", "an account as the creator", "numbers for false and true", "text as the key", "text as the signature"]
def contract_id(kind, by, salt): return hashlib.sha256(u32(8) + hashlib.sha256(b"hostcheck").digest() + u32(0) + u32(kind) + u32(0) * (kind == 0) + by + salt).digest()
def crafted(which, good, code, makers):
    """good: what bare gives, a map of the key, the creator and the signature."""
    pub, by, sig = good[28:1980], good[1988:2028], good[2032:]
    f, t, v, maker = u32(0) + u32(0), u32(0) + u32(1), u32(1), contract_id(0, makers, code)
    assert good == given_pq(pub, by, sig[8:8 + 3309]) and by == u32(18) + u32(1) + maker
    def table(*kv): return u32(17) + u32(1) + u32(len(kv)) + b"".join(k + x for k, x in kv)
    def text(b): return u32(14) + b[4:]
    def wallet(k): return contract_id(1, maker, hashlib.sha256(k).digest())
    def foreign(higher): return next(k for k in (pub[:-1] + bytes([i]) for i in range(256)) if k != pub and (wallet(k) > wallet(pub)) == higher)
    key, by, sig = (f, blob(pub)), (t, by), (v, sig)
    return [table(key, by, sig), table(key, by, sig, (u32(3) + u32(7), blob(b"x"))), table((f, blob(foreign(True))), by, sig), table((f, blob(foreign(False))), by, sig), table((f, blob(foreign(False))), (t, key[1]), sig),
            table(by, key, sig), table((f, blob(foreign(True))), key, by, sig), table(key, by, (t, key[1]), sig), table(key, by), table(key, sig), table(by, sig), table(), vec(key[1], by[1], sig[1]), v, sig[1],
            table(key, (t, address(maker)), sig), table(sig, (u32(3) + u32(0), key[1]), (u32(3) + u32(1), by[1])), table((f, text(key[1])), by, sig), table(key, by, (v, text(sig[1])))][which]


def sign(how, *a):
    """What a wallet is given, in hex, from somebody who is not simply its owner. Called by hostcheck, with the payload last."""
    payload = bytes.fromhex(a[-1])
    if how in ("crafted", "maker"):
        good = bytes.fromhex(subprocess.run(["tests/pqsign.sh", DIR, "pq", a[1], a[-1]], capture_output=True, text=True).stdout)
        code_, makers = open(a[2], "rb").read(), bytes.fromhex(a[3])
        if how == "crafted": return crafted(int(a[0]), good, hashlib.sha256(code_).digest(), makers)
        return given_pq(code_, address(makers), good[2040:][:3309])         # the only key and creator that lead to the first instance: its own code, and the account
    kind, d, by = a[:3]                                                    # and "context", for a signature that is right but made for something else
    def openssl(key, msg):
        path = f"{d}/{key}-{os.getpid()}"
        open(path, "wb").write(msg)
        subprocess.run([OPENSSL, "pkeyutl", "-sign", "-rawin", "-inkey", f"{d}/{key}.pem", "-in", path, "-out", path + ".sig"], check=True)
        return open(path + ".sig", "rb").read()
    pq = open(f"{d}/{kind}.pub", "rb").read()
    if kind == "pq":
        path = f"{d}/context-{os.getpid()}"
        if a[3] == "context":
            open(path, "wb").write(payload)
            return given_pq(pq, address(bytes.fromhex(by)), subprocess.run([OPENSSL, "pkeyutl", "-sign", "-rawin", "-inkey", f"{d}/pq.pem", "-in", path, "-pkeyopt", "hexcontext-string:" + payload.hex()], check=True, capture_output=True).stdout)
        return given_pq(pq, address(bytes.fromhex(by)), openssl(kind, payload))
    s = openssl(kind, payload)
    return vec(address(bytes.fromhex(by)), blob(s[:16] + pq + s[16:]))


def salt(kind, seed):
    """The salt of this key's wallet, and the account that created the makers."""
    return subprocess.run(["build/pqsign", kind, seed], capture_output=True, text=True).stdout.strip().split(",")
def by(kind, seed, *account): return " ".join([f"tests/pqsign.sh {DIR} {kind} {seed}", *account])
def code(wasm): return hashlib.sha256(open(wasm, "rb").read()).hexdigest()


def host(who, signer, *calls, more=()):
    """who: how to create the wallet W, and whatever it needs before that."""
    r = subprocess.run([HOST, "build/batch.wasm", "--xlm", "0", *who, "--signs", f"W={signer}", *more, "xlm.transfer", "source", "W", "i128:1000000", *[x for c in calls for x in ("--", *c.split())]], capture_output=True, text=True)
    lines = [l for l in r.stdout.split("\n") if l.startswith("invoke") and " hold " not in l and "simulation reports" not in l]
    return ["ok" if ": ok" in l or (": undamaged accepted" in l and " 0 of them" in l) else l for l in lines][1:], r.stdout + r.stderr


def check(wasm, kind, seeds, damaged, made=False, maker="build/maker.wasm"):
    """What is wrong with this wallet, or None. made: by its maker, as bare does it. Then replays and the maker are tried too."""
    mine, other = seeds
    pay = "xlm.transfer W acct:9 i128:"
    key, makers = salt(kind, mine)
    if kind == "pq": maker = wasm                                           # it is its own maker
    account = [] if made else [ACCOUNT]
    who = ["--with", f"M={maker}#{code(wasm)},{makers}", "--with", f"W={wasm}#{key},M"] if made else ["--with", f"W={wasm}#{key},{ACCOUNT}"]
    got, text = host(who, by(kind, mine, *account), *[f"agreed {pay}{n}" for n in (1, 2, 3)])
    if got != ["ok"] * 3: return f"does not work for its owner: {got[:1] or text[-300:]}"
    got, text = host(who, by(kind, mine, *account), f"fuzz {damaged} {pay}4")
    if got != ["ok"]: return "accepts a damaged signature:" + (re.findall(r"ACCEPTED: (.*)", text) or [text[-300:]])[0]
    if host(who, by(kind, other, *account), f"agreed {pay}5")[0] == ["ok"]: return "obeys another key"
    if not made: return None
    # The same key has a second wallet here, V. What is signed for one is not good for the other.
    got, _ = host(who, by(kind, mine), f"hold {pay}7", f"again {pay}8", "again xlm.transfer W acct:8 i128:7", "again xlm.approve W acct:9 i128:7 1050", "again:V xlm.transfer W acct:9 i128:7", "again:V xlm.transfer V acct:9 i128:7",
                  f"@8 again {pay}7", f"again {pay}7", f"@8 again {pay}7", "W.__check_auth hex:00 void []", "W.__check_auth hex:" + "00" * 32 + " [] []", more=["--with", f"V={wasm}#{key},{ACCOUNT}"])
    if [g == "ok" for g in got] != [False] * 5 + [True] + [False] * 4: return f"replays: {got}"
    # The maker creates this code for anybody, once for each key, and nothing else for anybody.
    creator, new = "acct:" + makers, "cd" * 32
    def make(what, by=creator, key=new): return f"M. {by} hex:{code(what)} hex:{key}"
    got, _ = host(who, by(kind, mine), "@9 " + make(wasm), "@9 " + make(wasm), "@9 " + make(wasm, key=key), *[make(f"build/{w}.wasm", key="ab" * 32) for w in ("small", "maker", "batch")],
                  *[make(wasm, b, "ab" * 32) for b in ("acct:9", "source", "self", "M")], make(wasm, key="ab" * 31), f"agreed {pay}9", more=["--also", "build/small.wasm"])
    if [g == "ok" for g in got] != [True] + [False] * 10 + [True]: return f"the maker: {got}"
    if kind != "pq": return None
    for i, what in enumerate(CRAFTED):
        got, text = host(who, f"python3 -I tests/pqwallets.py sign crafted {i} {mine} {wasm} {makers}", f"agreed {pay}10")
        if (got == ["ok"]) != (i < 2): return f"given {what}: {got or text[-300:]}"
    # The first instance is a contract like the wallets, so it can be sent money, and nobody can take it out.
    got, text = host(who, by(kind, mine), "xlm.transfer source M i128:1000", "agreed xlm.transfer M acct:9 i128:1", f"W. M hex:{code(wasm)} hex:{new}", f"W. M hex:{key} hex:{new}", more=["--signs", f"M=python3 -I tests/pqwallets.py sign maker 0 {mine} {wasm} {makers}"])
    if [g == "ok" for g in got] != [True, False, False, False]: return f"the first instance: {got or text[-300:]}"
    return None


def openssl_owner(wasm, kind):
    d = f"{DIR}/openssl"
    os.makedirs(d, exist_ok=True)
    subprocess.run([OPENSSL, "genpkey", "-algorithm", "SLH-DSA-SHA2-128s" if kind == "hash" else "ML-DSA-65", "-out", f"{d}/{kind}.pem"], check=True, capture_output=True)
    pub = subprocess.run([OPENSSL, "pkey", "-in", f"{d}/{kind}.pem", "-pubout", "-outform", "DER"], check=True, capture_output=True).stdout[-(32 if kind == "hash" else 1952):]
    open(f"{d}/{kind}.pub", "wb").write(pub)
    key = (pub if kind == "hash" else hashlib.sha256(pub).digest()).hex()
    got, text = host(["--with", f"W={wasm}#{key},{ACCOUNT}"], f"python3 -I tests/pqwallets.py sign openssl {kind} {d} {ACCOUNT}", *[f"agreed xlm.transfer W acct:9 i128:{n}" for n in (1, 2, 3)])
    if got != ["ok"] * 3: return f"does not accept OpenSSL's signatures: {text[-400:]}"
    if kind == "pq" and host(["--with", f"W={wasm}#{key},{ACCOUNT}"], f"python3 -I tests/pqwallets.py sign openssl {kind} {d} {ACCOUNT} context", "agreed xlm.transfer W acct:9 i128:4")[0] == ["ok"]: return "accepts a signature with a context"
    return None


HARMLESS = { # changes that nothing can notice, each looked at by hand: which byte of the module, and one more or one less
    "maker": {"the oldest protocol it says it needs": "94-"},
    "pq": {},
    "hash": {
        "the oldest protocol it says it needs": "1020-", "twice as much memory": "128+", "how the numbers in memory are said to be aligned": "643+ 772+ 932+",
        "compares, divides or shifts with a sign, and nothing is ever negative": "309- 326- 374- 395- 409- 500- 523- 535- 539- 552- 605+ 634+ 798- 812+ 835- 836- 871- 872- 900- 901-",
        "exclusive or, where the bits are 0": "177+ 185+ 202+ 224+ 413+", "minus one instead of plus one, and only odd or even counts": "299+",
        "reads another byte, or a sign, that is then masked off": "397+ 397- 525+ 525-",
        "writes or clears one or more bytes too many, where 0 is right or something else is written next": "317+ 327+ 484+ 501+ 512+ 592+ 619+ 639+ 644+ 700+ 721+ 735+ 757+ 955+ 965+",
        "a value or an argument that nobody uses": "135+ 283+ 283- 379+ 379- 663+ 663- 708+ 710+ 743+", "another variable that is the same by then": "653-"}}


def main():
    if sys.argv[1:2] == ["sign"]: print(sign(*sys.argv[2:]).hex()); return 0
    shutil.rmtree(DIR, ignore_errors=True); os.makedirs(DIR)
    dice = random.Random(int(os.environ.get("SEED", 1)))
    def seeds(): return dice.randbytes(32).hex(), dice.randbytes(32).hex()
    damaged, bad = int(os.environ.get("DAMAGED", 2000)), 0
    if len(sys.argv) == 3: print(check(sys.argv[1], sys.argv[2], seeds(), damaged, "MADE" in os.environ) or "all passed"); return 0
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        todo = {}
        for kind in "pq", "hash":
            todo |= {pool.submit(check, f"build/{kind}.wasm", kind, seeds(), damaged // 8, True): kind for _ in range(8)}
            if OPENSSL: todo[pool.submit(openssl_owner, f"build/{kind}.wasm", kind)] = kind
        todo |= {pool.submit(check, "build/hash-small.wasm", "hash", seeds(), damaged // 8): "hash-small"}
        for f, kind in todo.items():
            if f.result(): print("WRONG:", kind, f.result()); bad += 1
        print(f"signatures: {damaged} damaged ones for each wallet, {'OpenSSL agrees' if OPENSSL else 'no OpenSSL here that knows them'}", flush=True)
        # Every byte of all three, one more and one less. Most are not a valid module any more, and the rest has to fail above.
        two = seeds()
        def broken(kind, code, i, d):
            path = f"{DIR}/{kind}{i}{d}"
            open(path, "wb").write(code[:i] + bytes([(code[i] + d) % 256]) + code[i + 1:])
            try: return check("build/hash.wasm", "hash", two, 60, True, path) if kind == "maker" else check(path, kind, two, 60, kind == "pq")
            finally: os.remove(path)
        for kind in HARMLESS:
            code_ = open(f"build/{kind}.wasm", "rb").read()
            known = set(" ".join(HARMLESS[kind].values()).split())
            todo = {f"{i}{'+' if d > 0 else '-'}": pool.submit(broken, kind, code_, i, d) for i in range(len(code_)) for d in (1, -1)}
            missed = [w for w, f in todo.items() if not f.result() and w not in known]
            print(f"{kind}: {len(code_)} bytes, {len(todo)} changes to them, {len(known)} of which do no harm" + (f". NOT NOTICED: {' '.join(missed)}" if missed else ""), flush=True)
            bad += len(missed)
    print("FAILED" if bad else "all passed")
    return bool(bad)


if __name__ == "__main__": sys.exit(main())
