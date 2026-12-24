#!/usr/bin/env python3
"""Everything that has to hold for pq.wat and pq.c. Offline, about a minute. testnet.py does it for real.

contract  who gets in and who does not, in Stellar's own contract host. Then every byte is changed, one more and one less: is it noticed?
host      what a transaction says it touches is what the host touches, and what it declares is enough
games     seqtest.c, liars.c and tests/storetest.c: repeated commands, and validators and a store that lie, also against whole commands
mutants   the protection against paying twice is broken in 36 ways, one at a time. Is each noticed?

Needs wat2wasm, tests/hostcheck, and for one check an OpenSSL that knows ML-DSA. test.py NAME... runs only those.
"""
import base64, concurrent.futures, hashlib, os, random, re, shutil, subprocess, sys

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIR = os.environ.setdefault("PQ_DIR", "build/pqclient" + "".join("-" + a for a in sys.argv[1:]))                          # so that parts can run at once
HOST = "tests/hostcheck/target/release/hostcheck"
FLAGS = "-std=c11 -Oz -ffreestanding -nostdinc -fno-stack-protector -Wno-unused-function -Wl,-dead_strip".split()
def cc(out, src, *more): subprocess.run(["clang", *FLAGS, *more, "-o", out, src], check=True)
def out(*a, **k): return subprocess.run(a, capture_output=True, text=True, **k)
def swap(text, *pairs):
    for old, new in pairs:
        assert text.count(old) == 1, (text.count(old), old)
        text = text.replace(old, new)
    return text


# ---- the contract ------------------------------------------------------------------------------------------------------
OPENSSL = next((t for t in (os.environ.get("OPENSSL"), "/opt/homebrew/opt/openssl@3/bin/openssl", shutil.which("openssl")) if t and b"ML-DSA-65" in out(t, "list", "-signature-algorithms").stdout.encode()), None)
PROBE, ACCOUNT = f"{DIR}/probe", "05" * 32                                      # ACCOUNT creates wallets without a maker
F, T, V = bytes(8), bytes(7) + b"\1", bytes(3) + b"\1"                           # false, true and void
def n4(n): return n.to_bytes(4, "big")
def blob(b): return n4(13) + n4(len(b)) + b + bytes(-len(b) % 4)
def by_contract(k): return n4(18) + n4(1) + k
def by_account(k): return n4(18) + n4(0) + n4(0) + k
def table(*kv): return n4(17) + n4(1) + n4(len(kv)) + b"".join(k + v for k, v in kv)
def contract_id(by, salt): return hashlib.sha256(n4(8) + hashlib.sha256(b"hostcheck").digest() + n4(0) + (n4(1) if by[7] else n4(0)) + by[8:] + salt).digest()
def hashed(b): return hashlib.sha256(b).digest()
def open_given(v): return v[20:20 + 8 + 3312], v[20 + 3320 + 8:20 + 3320 + 8 + 40], v[-1960:]       # signature, creator, key: whole values

# What somebody could give the wallet instead of what the owner gives. The first two have to work, or the rest would prove nothing.
CRAFTED = {
    "what the owner gives": lambda s, c, k, o: table((F, s), (T, c), (V, k)), "an entry more": lambda s, c, k, o: table((F, s), (T, c), (V, k), (n4(3) + n4(7), blob(b"x"))),
    "a key whose wallet is higher": lambda s, c, k, o: table((F, s), (T, c), (V, o(True))), "a key whose wallet is lower": lambda s, c, k, o: table((F, s), (T, c), (V, o(False))),
    "that, and a signature as the creator": lambda s, c, k, o: table((F, s), (T, s), (V, o(True))), "the signature only where 1 leads": lambda s, c, k, o: table((T, s), (V, o(True))),
    "entries in another order": lambda s, c, k, o: table((V, k), (T, c), (F, s)), "two signatures": lambda s, c, k, o: table((F, s), (F, s), (T, c), (V, k)), "two creators": lambda s, c, k, o: table((F, s), (T, c), (T, c), (V, k)),
    "no signature": lambda s, c, k, o: table((T, c), (V, k)), "no creator": lambda s, c, k, o: table((F, s), (V, k)), "no key": lambda s, c, k, o: table((F, s), (T, c)), "nothing": lambda s, c, k, o: table(),
    "a list": lambda s, c, k, o: n4(16) + n4(1) + n4(3) + s + c + k, "void": lambda s, c, k, o: V, "only the signature": lambda s, c, k, o: s, "an account as the creator": lambda s, c, k, o: table((F, s), (T, by_account(c[8:])), (V, k)),
    "key and signature changed over": lambda s, c, k, o: table((F, k), (T, c), (V, s)), "text as the key": lambda s, c, k, o: table((F, s), (T, c), (V, n4(14) + k[4:])), "text as the signature": lambda s, c, k, o: table((F, n4(14) + s[4:]), (T, c), (V, k)),
}
def sign(how, *a):
    """What a wallet is given by somebody who is not simply its owner. The host calls this, with the payload last."""
    payload = bytes.fromhex(a[-1])
    if how == "openssl":                                                        # a[0]: its key, a[1]: the context
        path = f"{DIR}/openssl-{os.getpid()}"
        open(path, "wb").write(payload)
        context = {"payload": ["-pkeyopt", "hexcontext-string:" + payload.hex()], "none": [], "other": ["-pkeyopt", "hexcontext-string:" + "00" * 32]}[a[1]]
        s = subprocess.run([OPENSSL, "pkeyutl", "-sign", "-rawin", "-inkey", a[0], "-in", path, *context], check=True, capture_output=True).stdout
        return table((F, blob(s)), (T, by_account(bytes.fromhex(ACCOUNT))), (V, blob(open(a[0] + ".pub", "rb").read())))
    seed, wasm, makers = a[:3]                                                  # the wallet of seed, whose code is wasm
    code, account = open(wasm, "rb").read(), by_account(bytes.fromhex(makers))
    maker = by_contract(contract_id(account, hashed(code)))
    s, c, k = open_given(bytes.fromhex(out(PROBE, seed, "c" + maker[8:].hex(), a[-1]).stdout))
    if how == "maker": return table((F, s), (T, account), (V, blob(code)))        # the only key and creator that lead to the first instance: its own code, and the account
    def other(higher):
        pub = k[8:]
        return next(blob(p) for p in (pub[:-1] + bytes([i]) for i in range(256)) if p != pub and (contract_id(maker, hashed(p)) > contract_id(maker, hashed(pub))) == higher)
    return list(CRAFTED.values())[int(how)](s, c, k, other)

def call_host(who, signer, *calls, more=()):
    r = out(HOST, f"{DIR}/pq.wasm", "--xlm", "0", *who, "--signs", f"W={signer}", *more, "xlm.transfer", "source", "W", "i128:1000000", *[x for c in calls for x in ("--", *c.split())])
    lines = [l for l in r.stdout.split("\n") if l.startswith("invoke") and " hold " not in l and "simulation reports" not in l]
    return [": ok" in l or (": undamaged accepted" in l and " 0 of them" in l) for l in lines][1:], r.stdout + r.stderr
def attack(wasm, seed, others, damaged):
    """What is wrong with this code as a wallet, or None."""
    pay, me = "xlm.transfer W acct:9 i128:", f"python3 -I {os.path.abspath(__file__)} sign"
    code = hashed(open(wasm, "rb").read()).hex()
    key, makers = out(PROBE, seed).stdout.split(",")
    maker = "c" + contract_id(by_account(bytes.fromhex(makers)), bytes.fromhex(code)).hex()
    who, owner = ["--with", f"M={wasm}#{code},{makers}", "--with", f"W={wasm}#{key},M"], f"{PROBE} {seed} {maker}"
    def want(what, results, signer, *calls, **k):
        got, text = call_host(who, signer, *calls, **k)
        return None if got == results else f"{what}: {got} {text[-300:] if len(got) != len(results) else ''}"
    # The owner, and what a signature is good for: this call, from this wallet, once, until it ends. V is a second wallet of the same key.
    wrong = want("the owner", [True] * 3, owner, *[f"agreed {pay}{n}" for n in (1, 2, 3)]) or want("damaged signatures", [True], owner, f"fuzz {damaged} {pay}4")
    wrong = wrong or want("replays", [False] * 5 + [True] + [False] * 4, owner, f"hold {pay}7", f"again {pay}8", "again xlm.transfer W acct:8 i128:7", "again xlm.approve W acct:9 i128:7 1050",
                          "again:V xlm.transfer W acct:9 i128:7", "again:V xlm.transfer V acct:9 i128:7", f"@8 again {pay}7", f"again {pay}7", f"@8 again {pay}7", "W.__check_auth hex:00 void []",
                          "W.__check_auth hex:" + "00" * 32 + " [] []", more=["--with", f"V={wasm}#{key},{ACCOUNT}"])
    # The maker creates this code for anybody, once for each key, and nothing else for anybody.
    def make(what, by="acct:" + makers, key="ab" * 32): return f"M. {by} hex:{what} hex:{key}"
    wrong = wrong or want("the maker", [True] + [False] * 8 + [True], owner, "@9 " + make(code, key="cd" * 32), "@9 " + make(code, key="cd" * 32), "@9 " + make(code, key=key), make(hashed(open(f"{DIR}/other.wasm", "rb").read()).hex()),
                          *[make(code, b) for b in ("acct:9", "source", "self", "M")], make(code, key="ab" * 31), f"agreed {pay}9", more=["--also", f"{DIR}/other.wasm"])
    # The first instance is a contract like the wallets, so it can be sent money, and nobody can take it out.
    wrong = wrong or want("the first instance", [True, False, False, False], owner, "xlm.transfer source M i128:1000", "agreed xlm.transfer M acct:9 i128:1", f"W. M hex:{code} hex:{'cd' * 32}", f"W. M hex:{key} hex:{'cd' * 32}",
                          more=["--signs", f"M={me} maker {seed} {wasm} {makers}"])
    for o in others: wrong = wrong or want("somebody else's key", [False], f"{PROBE} {o} {maker}", f"agreed {pay}5")
    for i, name in enumerate(CRAFTED):
        if wrong: break
        got, text = call_host(who, f"{me} {i} {seed} {wasm} {makers}", f"agreed {pay}10")
        if got != [i < 2]: wrong = f"{name}: {got} {text[-300:]}"
    return wrong
def openssl():
    pem = f"{DIR}/openssl.pem"
    out(OPENSSL, "genpkey", "-algorithm", "ML-DSA-65", "-out", pem)
    pub = subprocess.run([OPENSSL, "pkey", "-in", pem, "-pubout", "-outform", "DER"], check=True, capture_output=True).stdout[-1952:]
    open(pem + ".pub", "wb").write(pub)
    return [call_host(["--with", f"W={DIR}/pq.wasm#{hashed(pub).hex()},{ACCOUNT}"], f"python3 -I {os.path.abspath(__file__)} sign openssl {pem} {c}", "agreed xlm.transfer W acct:9 i128:4")[0] for c in ("payload", "none", "other")] == [[True], [False], [False]]
def contract():
    code = open(f"{DIR}/pq.wasm", "rb").read()
    dice = random.Random(int(os.environ.get("SEED", 1)))
    def seeds(n): return [dice.randbytes(32).hex() for _ in range(n)]
    ok = code.hex() == out(PROBE, "code").stdout
    print(f"  {len(code)} bytes, {'the same in pq.wat and in the client' if ok else 'and NOT the ones in the client'}")
    def job(path, *a):
        wrong = attack(path, *a)
        if path != f"{DIR}/pq.wasm": os.remove(path)
        return wrong
    def changed(name, b):
        open(f"{DIR}/{name}.wasm", "wb").write(b)
        return f"{DIR}/{name}.wasm"
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        others = seeds(8)
        whole = [pool.submit(job, f"{DIR}/pq.wasm", s, others, 250) for s in seeds(8)] + [pool.submit(job, changed("same", code + bytes([0, 2, 1, 120])), seeds(1)[0], others, 60)]
        two = seeds(3)
        bytes_ = {(i, d): pool.submit(job, changed(f"{i}{d}", code[:i] + bytes([(code[i] + d) % 256]) + code[i + 1:]), two[0], two[1:], 60) for i in range(len(code)) for d in (1, -1)}
        for f in whole:
            if f.result(): ok = False; print("  WRONG", f.result())
        print(f"  8 wallets: replays, 2,000 damaged signatures, 8 other keys each, the maker, {len(CRAFTED)} ways to put the map together. Code that differs and does the same passes too")
        missed = [f"{i}{'+' if d > 0 else '-'}" for (i, d), f in bytes_.items() if not f.result()]
    print(f"  {len(bytes_)} changes to the bytes, " + (f"NOT NOTICED: {' '.join(missed)}" if missed else "all noticed"))
    if OPENSSL: o = openssl(); ok &= o; print("  OpenSSL's signatures do, with the right context only" if o else "  WRONG: OpenSSL's signatures")
    return ok and not missed


# ---- what is touched ---------------------------------------------------------------------------------------------------
def u32(b, at): return int.from_bytes(b[at:at + 4], "big")
def key(b, at): # one ledger key, and where it ends. Only the kinds this client uses
    kind = u32(b, at)
    if kind == 0: return ("account", b[at + 8:at + 40].hex()), at + 40
    if kind == 7: return ("code", b[at + 4:at + 36].hex()), at + 36
    if kind != 6 or u32(b, at + 4) != 1: raise ValueError
    who, at = b[at + 8:at + 40].hex(), at + 40
    if u32(b, at) == 20: return ("instance", who), at + 8
    if u32(b, at) == 21: return ("nonce", who), at + 16
    if u32(b, at) == 16 and b[at + 20:at + 27] == b"Balance" and u32(b, at + 32) == 1: return ("balance", who, b[at + 36:at + 68].hex()), at + 72
    raise ValueError
def declared(tx):
    """The footprint and the resources at the end of a transaction: found by reading it from everywhere it could start."""
    end, found = len(tx) - 76 - 20, []                                       # before one signature, and three numbers and a fee
    for start in range(len(tx)):
        try:
            if tx[start:start + 8] != b"\0\0\0\1\0\0\0\0": continue
            at, sets = start + 8, []
            for _ in range(2):
                n, at, keys = u32(tx, at), at + 4, []
                if n > 9: raise ValueError
                for _ in range(n): k, at = key(tx, at); keys.append(k)
                sets.append(sorted(keys))
            if at == end: found.append((sets, u32(tx, end), u32(tx, end + 8)))
        except (ValueError, IndexError): pass
    assert len(found) == 1, len(found)
    return found[0]
def strkey(s): return base64.b32decode(s)[1:33].hex()
def touched(text):
    sets = {"ro": [], "rw": []}
    for how, what in re.findall(r"^  (ro|rw) (.*) \(\d+ byte key\)$", text, re.M):
        c = re.findall(r"\bC[A-Z2-7]{55}\b", what)
        sets[how].append(("account", re.search(r"Uint256\((\w+)\)", what)[1]) if what.startswith("Account") else ("code", what.split()[1]) if what.startswith("ContractCode") else
                         ("instance", strkey(c[0])) if "Instance" in what else ("nonce", strkey(c[0])) if "Nonce" in what else ("balance", *map(strkey, c)))
    return [sorted(sets["ro"]), sorted(sets["rw"])], int(re.search(r"  cpu (\d+)", text)[1]), sum(map(int, re.findall(r"wrote (\d+) bytes", text)))
def host():
    seed, code = "11" * 32, hashed(open(f"{DIR}/pq.wasm", "rb").read())
    salt, makers = out(PROBE, seed).stdout.split(",")
    maker = "c" + contract_id(by_account(bytes.fromhex(makers)), code).hex()
    text = out(HOST, f"{DIR}/other.wasm", "--xlm", "0", "--with", f"M={DIR}/pq.wasm#{code.hex()},{makers}", "--with", f"W={DIR}/pq.wasm#{salt},M", "--signs", f"W={PROBE} {seed} {maker}",
               "xlm.transfer", "source", "W", "i128:5", "--", "agreed", "xlm.transfer", "W", "acct:9", "i128:2", "--", "agreed", "xlm.transfer", "W", "contract:9", "i128:2").stdout
    parts = re.split(r"^(?=\w[^\n]*: ok )", text, flags=re.M)
    ok = True
    for tx, begins in zip(out(PROBE, seed, "transactions").stdout.split(), ("invoke agreed xlm.transfer W acct:9", "invoke agreed xlm.transfer W contract:9", "invoke xlm.transfer source W", "make W")):
        says, work, bytes_ = declared(bytes.fromhex(tx))
        does, cpu, wrote = touched(next(p for p in parts if p.startswith(begins)))
        ok &= says == does and cpu <= work and wrote <= bytes_
        print(f"  {begins}: {'exactly' if says == does else 'NOT'} what it says it touches, {cpu:,} of {work:,} instructions, {wrote} of {bytes_} bytes written")
    return ok


# ---- games -------------------------------------------------------------------------------------------------------------
GAMES = "seqtest", "liars", "storetest"
def games(root="."):
    """The names of the games that go wrong."""
    os.makedirs(f"{root}/games", exist_ok=True)
    for name in GAMES:
        shutil.copy(f"tests/{name}.c" if name == "storetest" else f"pq/{name}.c", f"{root}/games")
        cc(f"{root}/games/{name}", f"{root}/games/{name}.c")
    r = {name: out(f"{root}/games/{name}") for name in GAMES}
    return [n for n in r if r[n].returncode or "all passed" not in r[n].stdout], "".join(x.stdout for x in r.values())


MUTANTS = [ # what is broken, the file, what is there, what takes its place
    ("permission lasts one ledger longer", "pq/pq.c", "last = p->max_ledger - 1;", "last = p->max_ledger;"),
    ("number does not follow the window", "src/tx.c", "store32be(b + 32, max_ledger);", "store32be(b + 32, 0);"),
    ("number follows only the window", "src/tx.c", "copy(b, by->request, 32); store32be", "zero(b, 32); store32be"),
    ("number follows the sequence number", "pq/pq.c", "permission_number(&x->by, p->max_ledger);", "(u64)p->seq;"),
    ("what is asked for is not in the number", "pq/pq.c", '    w_agreed(&w, &(invocation){x->xlm, "transfer", 3, &x->args});\n    copy', "    copy"),
    ("anybody can work the number out", "pq/pq.c", 'm->seed, "bare permission"', '(const u8[32]){0}, "bare permission"'),
    ("second form not known", "src/client.c", "by && form <= 3", "by && form <= 2"),
    ("first form not known", "src/client.c", "u8 form = 2; by", "u8 form = 3; by"),
    ("others not noticed beforehand", "src/client.c", "if (all > ours) c->elsewhere = slot;", ""),
    ("others not noticed on the way", "src/client.c", 'if (deliveries(set, "W", p->by, p->max_ledger) > mine) r->elsewhere = slot;', ""),
    ("own one counts as somebody else's", "src/client.c", "> mine) r->elsewhere", "> 0) r->elsewhere"),
    ("stops looking one ledger early", "src/client.c", "slot < window_end(r->ledger) && !r->elsewhere", "slot + 1 < window_end(r->ledger) && !r->elsewhere"),
    ("own earlier one not recognized", "src/client.c", "by ? c->own[i].delivers != 0 :", "by ? false :"),
    ("only the first is counted", "src/walk.c", "&& !s->count++) s->found", "&& !s->count && (s->count = 1)) s->found"),
    ("a lost sequence number is the end", "src/client.c", "r->dead = !p->by || mine;", "r->dead = true;"),
    ("an own earlier try is somebody else", "src/client.c", 'other ? deliveries(e, "T", p->by, p->max_ledger) : ours == PRESENT;', "ours == PRESENT;"),
    ("an own earlier try does not end it", "src/client.c", "r->dead = !p->by || mine;", "r->dead = !p->by;"),
    ("deliver: sends although it was sent", "src/run.c", "before = same_request(&LINE, &TX, by);", "before = null;"),
    ("deliver: says new although it was not", "src/run.c", 'known yet\\n");\n    return !before;', 'known yet\\n");\n    return true;'),
    ("deliver: says new when proven, although it was not", "src/run.c", "&t)) return !before;", "&t)) return true;"),
    ("deliver: does not wait although it failed", "src/run.c", "if (say(known, &t)) return !before;", "say(known, &t); if (known == RESULT_OK) return !before;"),
    ("deliver: goes on although it failed", "src/run.c", "if (known == RESULT_OK) sys_exit(1);", ""),
    ("deliver: waits although it worked", "src/run.c", "if (say(known, &t)) return !before;", "say(known, &t);"),
    ("deliver: asks the store once", "src/run.c", "if (s == RESULT_OK || now_ms() - began >= PROOF_MS) return s;", "return s;"),
    ("a failure is a success", "src/run.c", "return !r->code;", "return true;"),
    ("deliver: not proven counts as done", "src/run.c", "    unproven = true;\n", ""),
    ("deliver: may still be included counts as over", "src/run.c", "stop(UNSURE, problem);", "die(problem);"),
    ("the header can be any", "src/store.c", "if (!equal(h, header_hash, 32)) return RESULT_BAD;", ""),
    ("the results can be any", "src/store.c", "r.bad || !equal(h, want, 32) ?", "r.bad ?"),
    ("the events can be any", "src/store.c", "if (!equal(h, t.success_hash, 32)) return false;", ""),
    ("events of failed calls count", "src/store.c", "if (!equal(t.success_hash, none, 32)) {", "{ if (equal(t.success_hash, none, 32)) goto see; see:;"),
    ("any contract's transfer is XLM", "src/store.c", "!equal(r_hash(&e), m->xlm, 32)", "!r_hash(&e)"),
    ("any event is a transfer", "src/store.c", ' || !equal(name, "transfer", 8)', ""),
    ("fee bumps are not looked into", "src/store.c", "if (load32be(hash + 40) == 1) hash += 44;", ""),
    ("the file can be another ledger's", "src/store.c", "r_u32(&r) != ledger || r_u32(&r) != ledger ||", "!r_u32(&r) || !r_u32(&r) ||"),
    ("deliver: does not wait for the end", "src/run.c", "bool saw = outlast(&LINE, by, &r);", "bool saw = true;"),
    ("deliver: a thief later is not told", "src/run.c", "        if (r.elsewhere) by_somebody_else(r.elsewhere);\n        if (!saw)", "        if (!saw)"),
    ("deliver: not having seen is not told", "src/run.c", 'if (!saw) stop(', 'if (false) stop('),
]
def mutant(a):
    i, (what, file, old, new) = a
    d = f"{DIR}/{i}"
    for t in "src", "pq": shutil.copytree(t, f"{d}/{t}")
    text = swap(open(f"{d}/{file}").read(), (old, new))
    open(f"{d}/{file}", "w").write(text)
    return what, games(d)[0]
def mutants():
    only = os.environ.get("ONLY", "")                                           # those with this in their description
    with concurrent.futures.ThreadPoolExecutor(3) as pool: results = list(pool.map(mutant, [m for m in enumerate(MUTANTS) if only in m[1][0]]))
    for what, noticed in results: print(f"  noticed by {' and '.join(noticed)}: {what}" if noticed else f"  MISSED: {what}")
    return all(n for _, n in results)


if sys.argv[1:2] == ["sign"]: print(sign(*sys.argv[2:]).hex()); sys.exit()
shutil.rmtree(DIR, ignore_errors=True); os.makedirs(DIR)
subprocess.run(["wat2wasm", "pq/pq.wat", "-o", f"{DIR}/pq.wasm"], check=True)
open(f"{DIR}/other.wasm", "wb").write(open(f"{DIR}/pq.wasm", "rb").read() + bytes([0, 2, 1, 121]))   # other code
cc(PROBE, "pq/probe.c")
good = True
for name in sys.argv[1:] or ["contract", "host", "games", "mutants"]:
    if name == "games":
        for t in "src", "pq": shutil.copytree(t, f"{DIR}/now/{t}")
        wrong, text = games(f"{DIR}/now")
        if wrong: print("\n".join(l for l in text.split("\n") if "FAIL" in l or "twice" in l))
        print(f"  {text.count('ok    ')} checks against liars, {len(re.findall('ok    whole', text))} of them on whole commands")
        ok = not wrong
    else: ok = {"contract": contract, "host": host, "mutants": mutants}[name]()
    print("ok    " if ok else "FAIL  ", name, flush=True); good &= ok
print("all passed" if good else "FAILED")
sys.exit(not good)
