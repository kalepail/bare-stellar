#!/usr/bin/env python3
"""Everything that has to hold for pq.wat and pq.c. Offline, about a minute. testnet.py does it for real.

contract  attacks.py: who gets in and who does not, in Stellar's own contract host. Then every byte is changed, one more and one less: is it noticed?
client    each command would send what it was told, signed for that alone, to the right wallet, and never a list of keys that would lock it
host      what a transaction says it touches is what the host touches, and what it declares is enough
games     seqtest.c, liars.c and tests/storetest.c: repeated commands, and validators and a store that lie, also against whole commands
mutants   the protection against paying twice, losing the wallet and leaving keys in memory is broken in 116 ways, one at a time. Is each noticed?

Needs wat2wasm, tests/hostcheck, and for one check an OpenSSL that knows ML-DSA. test.py NAME... runs only those, and several can run at once.
"""
import base64, concurrent.futures, hashlib, hmac, os, random, re, shutil, subprocess, sys

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIR = os.environ.setdefault("PQ_DIR", "build/pqclient" + "".join("-" + a for a in sys.argv[1:]))                          # so that parts can run at once
os.environ["ATTACKS"] = os.path.abspath(f"{DIR}/attacks")
sys.dont_write_bytecode = True
import attacks
WALLET, COINS = f"{attacks.BUILD}/pq", "coins/coins.wasm"
FLAGS = "-std=c11 -Oz -ffreestanding -nostdinc -fno-stack-protector -Wno-unused-function -Wl,-dead_strip".split()
def cc(out, src, *more): subprocess.run(["clang", *FLAGS, *more, "-o", out, src], check=True)
def out(*a, **k): return subprocess.run(a, capture_output=True, text=True, **k)
def swap(text, *pairs):
    for old, new in pairs:
        assert text.count(old) == 1, (text.count(old), old)
        text = text.replace(old, new)
    return text


# ---- the client --------------------------------------------------------------------------------------------------------
PROBE = f"{DIR}/probe"
def crc16(b):
    c = 0
    for x in b:
        c ^= x << 8
        for _ in range(8): c = (c << 1 ^ (0x1021 if c & 0x8000 else 0)) & 0xffff
    return c.to_bytes(2, "little")
def ml(seed): return hmac.new(bytes.fromhex(seed), b"bare ML-DSA-65", hashlib.sha256).digest()          # of the secret key in the file, the part that signs for the wallet
def lists(probe):
    """What is wrong with the lists of keys that the client asks for. A wallet whose list is wrong is lost."""
    dice, wrong = random.Random(int(os.environ.get("SEED", 1))), []
    for i in range(60):
        seed, others = dice.randbytes(32).hex(), [dice.randbytes(32) for _ in range(i % 8)]
        if i % 3 == 0: others = [dice.randbytes(1) * 31 + o[:1] for o in others[:1]] + [(others[0][:1] * 31 + bytes([k]) if k % 2 else o) for k, o in enumerate(others[1:])]      # nearly the same
        mine = hashlib.sha256(attacks.public(ml(seed))).digest()
        def ask(ids): r = out(probe, seed, "keys", *[o.hex() for o in ids]); return r.stdout if r.returncode == 0 else None
        kept = attacks.table(*[(attacks.raw(k), attacks.raw(b"")) for k in sorted([mine, *others])])
        if ask(others) != kept.hex(): wrong.append(f"{len(others)} other keys")
        more = others[:6] + [dice.choice([mine, *others[:6]])]; dice.shuffle(more)
        if ask(more) is not None: wrong.append("a key twice")
    if ask([dice.randbytes(32) for _ in range(8)]) is not None: wrong.append("9 keys")
    return sorted(set(wrong))
def sender(d, to):
    """The program in d/src and d/pq, but it prints what it would send. All else is the same, from the words on the command line to the signatures."""
    for t in "src", "pq": shutil.copytree(f"{d}/{t}", f"{to}/{t}")
    text = open(f"{to}/src/run.c").read()
    open(f"{to}/src/run.c", "w").write(swap(text, ("static bool deliver(", "static bool really_deliver(")) + '''
static bool deliver(const char *step, const char *payer, const permission *by, builder build, const void *what) {
    tx_params p = {.seq = 1, .max_ledger = 1008, .inclusion_fee = 100, .by = by}; u8 net[32]; keypair k;
    load_key(&k, payer); copy(p.source, k.pub, 32); network_id(net, ON->passphrase);
    for (; ; p.restore = true) {
        if (!build(&TX, net, &p, &k, what)) die("could not build it");
        print(p.restore ? "back " : "tx "); print_hex(tx_envelope(&TX), tx_size(&TX)); print("\\n");
        if (p.restore) break;                                  // back: the same if something was archived
    }
    return true;
}''')
    cc(f"{to}/pq/pq", f"{to}/pq/pq.c")
    return lambda *a: out(f"{to}/pq/pq", *map(str, a))
SOROSWAP = [(base64.b32decode(at)[1:33], bytes.fromhex(code)) for at, code in (("CCJUD55AG6W5HAI5LRVNKAE5WDP5XGZBUDS5WNTIVDU7O264UZZE7BRD", "4b95bbf9caec2c6e00c786f53c5f392c2fcdb8435ac0a862ab5e0645eb65824c"), ("CCBX3NZTCQLQFSPG7HBOKL4P2RVPOPVFHDNRTOSCCJWBTPL2GHEH7RQS", "8447525edd62f72ffaf52136358034657ea0511a8fec1cd0ebde649f86cca464"))]   # the router, the pool
def commands(d):
    """What is wrong with what the commands would send, compared with what is worked out here. And with key files, whole and damaged."""
    to = f"{d}/sender"; pq, wrong = sender(d, to), []
    net, n4 = hashlib.sha256(b"Test SDF Network ; September 2015").digest(), attacks.n4
    said = lambda r, kind: re.search(rf"\b{kind}[A-Z2-7]{{55}}\b", r.stdout)[0]
    def check(what, ok):
        if not ok: wrong.append(what)
    path = lambda k: f"{to}/{k}"
    first = pq("keygen", path("a")); at = said(first, "C"); W = bytes.fromhex(strkey(at)); text, public, ids, account = {"a": first}, {}, {}, {}
    for k in "bcdefgh": text[k] = pq("keygen", path(k), at)
    if any(r.returncode for r in text.values()): return ["keygen"]
    for k in text:
        public[k] = attacks.public(ml(strkey(open(path(k)).read()[:56]))); ids[k] = hashlib.sha256(public[k]).digest(); account[k] = bytes.fromhex(strkey(said(text[k], "G")))
        check("what keygen says", strkey(said(text[k], "X")) == ids[k].hex() and said(text[k], "C") == at and pq("address", path(k)).stdout == text[k].stdout)
    names = {k: said(text[k], "X") for k in text}
    xlm = hashlib.sha256(n4(8) + net + n4(1) + n4(0)).digest(); G, C = bytes([9]) * 32, bytes([8]) * 32
    key = lambda version, b: (lambda x: base64.b32encode(x + crc16(x)).decode().rstrip("="))(bytes([version << 3]) + b)
    call = lambda who, name, *args: n4(1) + who + n4(len(name)) + attacks.pad(name.encode()) + n4(len(args)) + b"".join(args)
    listed = lambda ks: attacks.table(*[(attacks.raw(h), attacks.raw(b"")) for h in sorted(ids[k] for k in ks)])
    numbers = {}
    def asked(what, call, signer, payer, *words, inside=None):
        """One transaction, from payer, with this call and nothing else, and for this call alone the signature of this key, good until the window ends. Without a key: whether the payer agrees to it. inside: the one call in it that is agreed to as well."""
        r = pq(*words); sent = re.findall(r"^tx (\w+)$", r.stdout, re.M); tx = bytes.fromhex(sent[0]) if len(sent) == 1 else b""
        begins = n4(0) + call + (n4(0) if signer is False else n4(1) + n4(0) + n4(0) + call + n4(0) if signer is True else n4(1) + n4(2) + n4(1) + W)      # call a contract, and permission: none, by the payer, or of the second kind by the wallet
        if r.returncode or tx.count(begins) != 1 or tx[8:40] != account[payer]: return check(what, False)
        if signer in (True, False): return
        i = tx.index(begins) + len(begins); number, last, given = tx[i:i + 8], tx[i + 8:i + 12], tx[i + 12:]
        sig, tree = given[28:28 + 3309], n4(0) + call + (n4(1) + n4(0) + inside if inside else b"") + n4(0)
        whole = attacks.table((attacks.false, attacks.raw(sig)), (attacks.void, attacks.raw(public[signer]))) + tree
        payload = hashlib.sha256(n4(10) + net + number + last + n4(1) + W + tree).digest()
        check(what, given.startswith(whole) and last == n4(1007) and attacks.library().ml_verify(sig, public[signer], payload) == 1)
        # Its number follows from the secret, the call and the window, and from the ledger of the last one if this is one more. For lists of keys not even from the call.
        h = lambda b: hashlib.sha256(b).digest(); asks = hmac.new(bytes.fromhex(strkey(open(path(signer)).read()[:56])), b"bare permission" + (b"" if words[0] == "allow" else tree), hashlib.sha256).digest()
        if words[-2] == "after": asks = h(asks + words[-1].to_bytes(8, "big"))
        check(f"number of: {what}", number == h(asks + n4(1008))[:8])
        numbers[what] = number
        return tx
    for ks in "a", "ab", "acb", "abcdefgh", "ba", "h": asked(f"allow {ks}", call(W, "", listed(ks)), ks[0], ks[0], "allow", path(ks[0]), *[names[k] for k in ks[1:]])
    # Also with a number, M... and W.... It is in the call that is signed. What the transaction touches is the same as without it.
    for name, versions, kind, who in ("an account", (6, 12), 2, G), ("a contract", (2, 22), 5, C):
        touches = []
        for n in None, 0, 7, 2**64 - 1:
            to_, at_ = ((attacks.account if who is G else attacks.contract)(who), key(versions[0], who)) if n is None else (attacks.numbered(kind, who, n), key(versions[1], who + n.to_bytes(8, "big")))
            touches.append(declared(asked(f"pay {name}, number {n}", call(xlm, "transfer", attacks.contract(W), to_, attacks.i128(5)), "a", "a", "pay", path("a"), at_, 5) or b""))
        check(f"what paying {name} touches", touches[0][0][1] and touches == touches[:1] * 4)
    asked("pay for somebody", call(xlm, "transfer", attacks.contract(W), attacks.account(G), attacks.i128(6)), "c", "b", "pay", path("b"), key(6, G), 6, path("c"))
    asked("fund", call(xlm, "transfer", attacks.account(account["b"]), attacks.contract(W), attacks.i128(7)), True, "b", "fund", path("b"), 7)
    wasm, maker = (hashlib.sha256(open(f"{WALLET}/{n}.wasm", "rb").read()).digest() for n in ("wallet", "maker"))
    M = hashlib.sha256(n4(8) + net + n4(0) + attacks.account(attacks.ACCOUNT)[4:] + maker).digest(); made = attacks.vec(attacks.void, listed("a"), attacks.void)
    check("where the wallet is", W == hashlib.sha256(n4(8) + net + n4(0) + n4(1) + M + hashlib.sha256(made + wasm).digest()).digest())
    asked("wallet", call(M, "", attacks.contract(M), attacks.raw(wasm), made, attacks.void), False, "b", "wallet", path("b"), path("a"))
    # Other tokens: assets with short and long codes, and the wallet's own, which the maker puts at an address of its own.
    issuer, coins = attacks.ACCOUNT, hashlib.sha256(open(COINS, "rb").read()).digest()
    contract_of = lambda code: hashlib.sha256(n4(8) + net + n4(1) + (n4(1) + code.encode().ljust(4, b"\0") if len(code) < 5 else n4(2) + code.encode().ljust(12, b"\0")) + n4(0) + issuer).digest()
    for i, code in enumerate(("A", "USDC", "ABCDE", "abcdefghij12")):
        asked(f"send {code}", call(contract_of(code), "transfer", attacks.contract(W), attacks.account(G), attacks.i128(20 + i)), "a", "a", "send", path("a"), f"{code}:{key(6, issuer)}", key(6, G), 20 + i)
        check(f"where {code} is", strkey(re.search("token +(C.{55})", pq("address", path("a"), f"{code}:{key(6, issuer)}").stdout)[1]) == contract_of(code).hex())
    asked("send USDC with a number", call(contract_of("USDC"), "transfer", attacks.contract(W), attacks.numbered(2, G, 7), attacks.i128(21)), "a", "a", "send", path("a"), f"USDC:{key(6, issuer)}", key(12, G + n4(0) + n4(7)), 21)
    owned = attacks.vec(attacks.contract(W)); T = hashlib.sha256(n4(8) + net + n4(0) + n4(1) + M + hashlib.sha256(owned + coins).digest()).digest()
    asked("send a token of ours", call(T, "transfer", attacks.contract(W), attacks.contract(C), attacks.i128(8)), "c", "b", "send", path("b"), key(2, T), key(2, C), 8, path("c"))
    asked("token", call(M, "", attacks.contract(M), attacks.raw(coins), owned, attacks.void), False, "b", "token", path("b"), path("a"))
    asked("mint", call(T, "mint", attacks.contract(W), attacks.i128(9)), "a", "b", "mint", path("b"), 9, path("a"))
    asked("send own", call(T, "transfer", attacks.contract(W), attacks.account(G), attacks.i128(10)), "a", "b", "send", path("b"), "own", key(6, G), 10, path("a"))
    # A swap: the router is asked, and may take that much XLM out of the wallet and no more. What it touches is what Stellar's servers said when they were asked, see swaps() in testnet.py.
    (router, router_code), (pool, pool_code) = SOROSWAP; usdc = "USDC:GBBD47IF6LWK7P7MDEVSCWR7DPUWV3NY3DTQEVFL4NAT4AQH3ZLLFLA5"
    U = bytes.fromhex(strkey(re.search("token +(C.{55})", pq("address", path("a"), usdc).stdout)[1])); u64 = lambda n: n4(5) + n.to_bytes(8, "big")
    exchange = lambda n, least: call(router, "swap_exact_tokens_for_tokens", attacks.i128(n), attacks.i128(least), attacks.vec(attacks.contract(xlm), attacks.contract(U)), attacks.contract(W), u64(2**64 - 1))
    paid = lambda n: call(xlm, "transfer", attacks.contract(W), attacks.contract(pool), attacks.i128(n))
    asked("swap", exchange(500, 100), "a", "a", "swap", path("a"), 500, 100, inside=paid(500)); asked("swap for somebody", exchange(501, 2**63 - 1), "c", "b", "swap", path("b"), 501, 2**63 - 1, path("c"), inside=paid(501))
    asked("swap once more", exchange(500, 100), "a", "a", "swap", path("a"), 500, 100, "after", 999, inside=paid(500))
    tx, back = [bytes.fromhex(t) for t in re.findall(r"^(?:tx|back) (\w+)$", pq("swap", path("a"), 500, 100).stdout, re.M)]; (says, work, wrote, read, _), more = declared(tx), declared(back); every, room = sorted(says[0] + says[1]), 34199 + 27692
    check("what a swap brings back", more[0] == [[], every] and sorted(more[4] or []) == [k for k in every if k[0] not in ("account", "nonce")] and more[1:4] == (work + 250 * room, wrote + 4096 + room, read + 4096 + room) and more[2] <= 132096 and u32(back, 40) - u32(tx, 40) == 3 * 10**7 + 500 * room)
    check("the page has another address for USDC", key(2, U) in open("wallet/public/app.js").read())
    check("what a swap touches", says == [sorted([("instance", x.hex()) for x in (xlm, U, router, W)] + [("code", x.hex()) for x in (wasm, router_code, pool_code)] + [("account", strkey(usdc[5:]))]),
        sorted([("balance", t.hex(), who.hex()) for t in (xlm, U) for who in (W, pool)] + [("instance", pool.hex()), ("nonce", W.hex())])])
    # The same once more: the same call with a number of its own, which follows from the ledger and from nothing else.
    more = [("pay", path("a"), key(6, G), 5), ("send", path("a"), "own", key(6, G), 10), ("mint", path("a"), 9), ("pay", path("b"), key(6, G), 5, path("a"))]
    calls = [call(xlm, "transfer", attacks.contract(W), attacks.account(G), attacks.i128(5)), call(T, "transfer", attacks.contract(W), attacks.account(G), attacks.i128(10)), call(T, "mint", attacks.contract(W), attacks.i128(9))]
    for i, words in enumerate(more):
        for ledger in 999, 1000, 2**32 - 1: asked(f"once more {i} {ledger}", (calls + calls[:1])[i], "a", "b" if i == 3 else "a", *words, "after", ledger)
    for what in ("token", path("a")), ("mint", path("a"), 3), ("address", path("a"), "own"): check(f"{what[0]} does not say where the token is", key(2, T) in pq(*what).stdout)
    # Rent: brought back first, then extended. For the wallet its code, itself and its XLM; for all the code there is, and the maker.
    code = lambda b: ("code", b.hex()); shared = [code(wasm), code(maker), code(coins), ("instance", M.hex())]; its = [code(wasm), ("instance", W.hex()), ("balance", xlm.hex(), W.hex())]
    for words, what, room in (("maker", path("a"), 30), shared, 4096 + os.path.getsize(COINS)), (("renew", path("b"), 30, path("a")), its, 4096):
        sent = [bytes.fromhex(t) for t in re.findall(r"^tx (\w+)$", pq(*words).stdout, re.M)]
        check(f"what {words[0]} keeps", [declared(t)[:4] for t in sent] == [([[], sorted(what)], 0, room, room), ([sorted(what), []], 0, 0, 0)])
        check(f"how long {words[0]} keeps it", len(sent) == 2 and sent[1].count(n4(25) + n4(0) + n4(30 * 17280 - 1)) == 1)
    n = [numbers.get(f"allow {k}") for k in ("a", "ab", "acb", "abcdefgh")]
    check("two changes of keys could count at once", len(set(n)) == 1 and len(set(numbers.values())) == len(numbers) - 3 - 3 and all(numbers[f"once more 0 {l}"] == numbers[f"once more 3 {l}"] for l in (999, 1000, 2**32 - 1)))
    # What has to be refused, and why.
    def refused(why, *words): r = pq(*words); check(f"not refused: {' '.join(map(str, words))[:60]}", r.returncode in (1, 2) and why in r.stdout + r.stderr and "tx " not in r.stdout)
    other = lambda s: s[:-1] + ("A" if s[-1] != "A" else "B")
    refused("exists already", "wallet", path("b"))
    good = key(6, issuer)
    for word in "", "USDC", f":{good}", "USDC:", f"US-C:{good}", f"ABCDEFGHIJKLM:{good}", f"USDC:{other(good)}", f"USDC:{key(2, C)}", f"USDC:{good}:", good, other(key(2, T)): refused("TOKEN is", "send", path("a"), word, key(6, G), 5)
    for word in "", 0, -1, "1.5", "1e3", 2**63, 2**64 + 5: refused("the amount is", "send", path("a"), key(2, T), key(6, G), word); refused("the amount is", "mint", path("a"), word); refused("STROOPS and LEAST", "swap", path("a"), word, 5); refused("STROOPS and LEAST", "swap", path("a"), 5, word)
    refused("the amount is", "send", path("a"), key(2, T), at, 5); refused("not valid", "send", path("a"), key(2, T), other(key(6, G)), 5)
    refused("the amount is", "pay", path("a"), key(22, W + bytes(8)), 5)        # the wallet itself, with a number
    for word in key(12, G + bytes(8)), key(22, C + bytes(8)): refused("not valid", "pay", path("a"), other(word), 5); refused("not valid", "pay", path("a"), word[:-1], 5)
    for words in (names["a"],), (names["b"], names["b"]), (names["b"], names["a"]): refused("name every key once", "allow", path("a"), *words)
    for word in at, said(first, "G"), other(names["b"]), names["b"][:-1], "": refused("KEY is what", "allow", path("a"), names["c"], word)
    for words in more:
        for word in "", 0, "x", -1, 2**32, 2**64 + 5: refused("after LEDGER", *words, "after", word)
        refused("it is pq", *words, "after", 5, 6)
    for words in ("fund", path("a"), 5), ("token", path("a")), ("allow", path("a")), ("renew", path("a"), 5), ("wallet", path("a")): refused("KEY is what" if words[0] == "allow" else "it is pq", *words, "after", 5)
    refused("it is pq allow", "allow", path("a"), *[names[k] for k in "bcdefghb"]); refused("it is pq allow", "allow")
    for word in "own", at, "USDC", "": refused("ASSET is", "moved", at, 1, 1, word)
    refused("may already exist", "keygen", path("a"))
    for word in other(at), names["b"], "": refused("WALLET is", "keygen", path("x"), word); check("a file was made for a wrong address", not os.path.exists(path("x")))
    # A key file with one line is the first key of its own wallet. What follows has to be the address of another, whole.
    secret, own = open(path("b")).read()[:56], None
    for more, works in ("", 1), ("\n", 1), (f"\n{at}", 1), (f"\r\n{at}\r\n", 1), (f"\n{at[:-1]}", 0), (f"\n{other(at)}\n", 0), (f"\n{secret}\n", 0), ("\nx", 0), (f"\n{at}\n" + "x" * 80, 0):
        open(path("x"), "w").write(secret + more); r = pq("address", path("x")); own = own or said(r, "C")
        check(f"key file {more[:20]!r}", r.returncode == (not works) and (not works or said(r, "C") == (at if at in more else own)) and own != at)
    if d != f"{DIR}/now": return wrong                                        # the rest is not about the changes that mutants() makes
    # new_key flushes file and directory (including "." when there is no slash), and dies if either fails.
    r = out("./pq/pq", "keygen", "bare", cwd=to); check("keygen without slash", r.returncode == 0 and os.path.exists(f"{to}/bare"))
    sys_src = open(f"{to}/src/sys.c").read()
    if "sys_sync(" not in sys_src or "sys_sync_dir(" not in sys_src: check("new_key flushes file and directory", False)
    else:
        for fail_at in 0, 1, 2:
            sdir = f"{to}/sync{fail_at}"; os.makedirs(f"{sdir}/sub", exist_ok=True)
            for t in "src", "pq": shutil.copytree(f"{to}/{t}", f"{sdir}/{t}")
            patched = re.sub(r"static bool sys_sync\(int fd\) \{[^}]+\}", lambda _: f'static int sync_n; static bool sys_sync(int fd) {{ (void)fd; sys_write(1, "SYNC\\n", 5); return ++sync_n != {fail_at}; }}', open(f"{sdir}/src/sys.c").read(), count=1)
            open(f"{sdir}/src/sys.c", "w").write(patched); cc(f"{sdir}/pq/pq", f"{sdir}/pq/pq.c")
            for rel in "bare", "sub/k":
                if os.path.exists(f"{sdir}/{rel}"): os.remove(f"{sdir}/{rel}")
                r = out("./pq/pq", "keygen", rel, cwd=sdir)
                check(f"keygen sync fail={fail_at} {rel}", (r.returncode == 0 and r.stdout.count("SYNC\n") == 2) if fail_at == 0 else (r.returncode != 0 and "wallet  " not in r.stdout))
    # reset.py refuses the committed maker account and writes a new one into MADE_THE_MAKER (comment and bytes), producing new wallet addresses.
    reset, defs = {}, re.search(r"^def change\(.*?(?=^FOLDER)", open("pq/reset.py").read(), re.S | re.M)[0] # the rest of that file runs at once
    if "def set_maker(" not in defs: check("reset.py rotates MADE_THE_MAKER", False)
    else:
        exec("import base64, re, sys\n" + defs, reset); set_maker = reset["set_maker"]
        old_c = open("pq/pq.c").read(); old_acct = re.search(r"MADE_THE_MAKER = \{false, \{ // the account that created it, (G[A-Z2-7]{55})", old_c)[1]
        new_acct = said(first, "G"); rdir = f"{to}/reset"; shutil.copytree(f"{to}/src", f"{rdir}/src"); shutil.copytree(f"{to}/pq", f"{rdir}/pq")
        try: set_maker(old_acct, old_c, f"{rdir}/pq/pq.c"); rejected = False
        except SystemExit: rejected = True
        set_maker(new_acct, old_c, f"{rdir}/pq/pq.c"); set_maker(new_acct, old_c, f"{rdir}/pq/pq.c")
        cc(f"{rdir}/pq/pq", f"{rdir}/pq/pq.c"); new_c = open(f"{rdir}/pq/pq.c").read()
        check("reset.py rotates MADE_THE_MAKER", rejected and new_acct in new_c and old_acct not in new_c and said(out(f"{rdir}/pq/pq", "address", path("a")), "C") != at)
    return wrong
def client():
    dice = random.Random(int(os.environ.get("SEED", 1)))
    good = out(PROBE, "code").stdout.split() == [open(f"{WALLET}/{n}.wasm", "rb").read().hex() for n in ("wallet", "maker")]
    print(f"  the contracts in the client are {'those in pq.wat and maker.wat' if good else 'NOT those in pq.wat and maker.wat'}")
    def job(seeds):
        """Its wallet is where the maker puts it, obeys what the client signs, and then obeys the key that the client named."""
        a, b, x = seeds; w = attacks.World("pq", WALLET, ml(a)); by = lambda s: ["--", "signs", f"W={PROBE} {s}"]
        named = hashlib.sha256(attacks.public(ml(b))).hexdigest(); keys = lambda s, *ids: ["--", "agreed", "W.", "val:" + out(PROBE, s, "keys", *ids).stdout]
        w.want("the client", [True, False, True, True, True, True, False, True], *by(a), *attacks.pay(1), *by(b), *attacks.pay(2), *by(a), *keys(a, named), *attacks.pay(3), *by(b), *attacks.pay(4), *keys(b), *by(a), *attacks.pay(5), *by(b), *attacks.pay(6))
        w.want("somebody else", [False], *by(x), *attacks.pay(1))
        return None if out(PROBE, a).stdout.split() == [w.W.hex(), w.M.hex(), attacks.ACCOUNT.hex()] else "the address", w.wrong
    with concurrent.futures.ThreadPoolExecutor(8) as pool: wrong = [x for r in pool.map(job, [[dice.randbytes(32).hex() for _ in range(3)] for _ in range(24)]) for x in r if x]
    print("  24 wallets: " + ("WRONG " + wrong[0] if wrong else "each is where the client says, obeys what it signs, and obeys another key once it was named"))
    bad, sent = lists(PROBE), commands(f"{DIR}/now")
    print("  120 lists of keys: " + (f"WRONG {bad}" if bad else "the key that signs is always in them, all are in order, and none is there twice"))
    print("  the commands: " + (f"WRONG {sent}" if sent else "each would send exactly what it was told, signed for that and nothing else, and refuses what is wrong"))
    return good and not wrong and not bad and not sent


# ---- what is touched ---------------------------------------------------------------------------------------------------
def u32(b, at): return int.from_bytes(b[at:at + 4], "big")
def key(b, at): # one ledger key, and where it ends. Only the kinds this client uses
    kind = u32(b, at)
    if kind == 0: return ("account", b[at + 8:at + 40].hex()), at + 40
    if kind == 1: n = {1: 44, 2: 52}[u32(b, at + 40)]; return ("trustline", b[at + 8:at + 40].hex()), at + 40 + n
    if kind == 7: return ("code", b[at + 4:at + 36].hex()), at + 36
    if kind != 6 or u32(b, at + 4) != 1: raise ValueError
    who, at = b[at + 8:at + 40].hex(), at + 40
    if u32(b, at) == 20: return ("instance", who), at + 8
    if u32(b, at) == 21: return ("nonce", who), at + 16
    if u32(b, at) == 16 and b[at + 20:at + 27] == b"Balance": at += 4 * (u32(b, at + 32) == 0); return ("balance", who, b[at + 36:at + 68].hex()), at + 72   # an account has one word more
    raise ValueError
def declared(tx):
    """The footprint and the resources at the end of a transaction: found by reading it from everywhere it could start."""
    end, found = len(tx) - 76 - 20, []                                       # before one signature, and three numbers and a fee
    for start in range(len(tx)):
        try:
            if tx[start:start + 7] != b"\0\0\0\1\0\0\0" or tx[start + 7] > 1: continue
            at, sets, archived = start + 8, [], None
            if tx[start + 7]:                                                 # a list of entries that may be archived
                if u32(tx, at) > 16: raise ValueError
                archived = [u32(tx, at + 4 + 4 * i) for i in range(u32(tx, at))]; at += 4 + 4 * u32(tx, at)
            for _ in range(2):
                n, at, keys = u32(tx, at), at + 4, []
                if n > 16: raise ValueError
                for _ in range(n): k, at = key(tx, at); keys.append(k)
                sets.append(sorted(keys))
            if archived is not None: archived = [keys[i] for i in archived]  # of those it writes, in that order
            if at == end: found.append((sets, u32(tx, end), u32(tx, end + 8), u32(tx, end + 4), archived))
        except (ValueError, LookupError): pass
    return found[0] if len(found) == 1 else ([[], []], 0, 0, 0, None)            # which is like nothing that happens
def strkey(s): return base64.b32decode(s)[1:33].hex()
def touched(text):
    sets = {"ro": [], "rw": []}
    for how, what in re.findall(r"^  (ro|rw) (.*) \(\d+ byte key\)$", text, re.M):
        c = re.findall(r"\b[CG][A-Z2-7]{55}\b", what)
        sets[how].append(("trustline", re.search(r"account_id: \S*Uint256\((\w+)\)", what)[1]) if what.startswith("Trustline") else ("account", re.search(r"Uint256\((\w+)\)", what)[1]) if what.startswith("Account") else ("code", what.split()[1]) if what.startswith("ContractCode") else
                         ("instance", strkey(c[0])) if "Instance" in what else ("nonce", strkey(c[0])) if "Nonce" in what else ("balance", *map(strkey, c)))
    return [sorted(sets["ro"]), sorted(sets["rw"])], int(re.search(r"  cpu (\d+)", text)[1]), sum(map(int, re.findall(r"wrote (\d+) bytes", text)))
def host(probe=None, quiet=False):
    PROBE = probe or f"{DIR}/probe"
    seed = "11" * 32; w = attacks.World("pq", WALLET, ml(seed)); own, made = out(PROBE, seed, "token").stdout.split()
    coins = open(COINS, "rb").read()
    keys = lambda n: ["--", "agreed", "W.", "val:" + out(PROBE, seed, "keys", *[f"{k:02x}" * 32 for k in range(1, n + 1)]).stdout]
    # In the order of probe.c. A long number is an address or a value of this test, and is not printed.
    calls = [attacks.words("agreed xlm.transfer W acct:9 i128:2"), attacks.words("agreed xlm.transfer W contract:9 i128:2"), keys(1), keys(7), None, None,
             *[attacks.words(f"agreed {c}") for c in ("A.transfer W acct:9 i128:2", "B.transfer W acct:9 i128:2", "A.transfer W contract:9 i128:2", "A.transfer W acct:7 i128:2")],
             ["--", "@9", "M.", w.make[1], "hex:" + hashlib.sha256(coins).hexdigest(), f"val:{made}", "void"],
             *[attacks.words(f"agreed {c}") for c in ("T.mint W i128:9", "T.transfer W acct:9 i128:2", "T.transfer W contract:9 i128:2")],
             *[["--", "agreed", f"{t}.transfer", "W", attacks.say(attacks.numbered(kind, bytes([9]) * 32, 2**63)), "i128:2"] for t in ("xlm", "T") for kind in (2, 5)]]
    steps = ["--", "signs", f"W={PROBE} {seed}", *attacks.words("A.transfer source W i128:9"), *attacks.words("B.transfer source W i128:9"), *[x for c in calls if c for x in c]]
    calls[4:6] = attacks.words("xlm.transfer source W"), ["--", "@9 M."]     # which happened before all others
    def happened(*more):
        if not all(w.host(*steps, options=["--asset", "A=TEST", "--asset", "B=TESTTOKEN", "--also", COINS, "--name", f"T={own}", *more])): return quiet or print(w.text[-3000:])
        parts = re.split(r"^(?=invoke [^\n]*: ok )", w.text, flags=re.M); did = parts[-(len(calls) - 2):]
        did[4:4] = [next(p for p in parts if p.startswith("invoke " + " ".join(c[1:]))) for c in calls[4:6]]
        return did
    did, anew = happened(), happened("--uncached")                              # the second time, all code has to be read anew, as after it was archived
    if not isinstance(did, list) or not isinstance(anew, list): return False
    ok = True
    sent = [bytes.fromhex(t) for t in out(PROBE, seed, "transactions").stdout.split()]
    if len(sent) != 2 * len(calls): return False
    for tx, again, call, once, later in zip(sent, sent[len(calls):], calls, did, anew):
        says, work, bytes_, read, _ = declared(tx)
        both, more = sorted(says[0] + says[1]), declared(again)              # sent again because something was archived: all is written, and all that can be archived is named, in order
        room = 4096 + (len(coins) if ("code", hashlib.sha256(coins).hexdigest()) in both else 0)
        back = more[0] == [[], both] and sorted(more[4] or []) == [k for k in both if k[0] not in ("account", "nonce", "trustline")] and more[1:4] == (work + 250 * (room - 4096), bytes_ + room, read + room) and u32(again, 40) == u32(tx, 40) + 3 * 10**7
        back &= tx[112:264] == again[112:264]                               # and it is the same call
        back &= all(int.from_bytes(t[-84:-76], "big") == u32(t, 40) for t in (tx, again))   # what it says it may cost is all that is offered, here without a tip
        (does, cpu, wrote), hard = touched(once), touched(later)[1]; back &= hard <= more[1]
        back &= all(int(re.search(r"  fee (\d+) stroops", x)[1]) <= u32(t, 40) for t, x in ((tx, once), (again, later)))      # and that is enough
        ok &= says == does and cpu <= work and wrote <= bytes_ and back
        if not quiet: print(f"  {' '.join(c if len(c) < 20 else '…' for c in call[1:])}: {'exactly' if says == does else 'NOT'} what it says it touches, {cpu:,} of {work:,} instructions ({hard:,} of {more[1]:,} with code from the archive), {wrote} of {bytes_} bytes written{'' if back else ', and WRONG when it is to bring entries back'}")
        if says != does and not quiet: print("    says", says, "\n    does", does)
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
    ("what is asked for is not in the number", "pq/pq.c", "    w_agreed(&w, &x->call);\n    load_key", "    load_key"),
    ("once more has the number of the first", "pq/pq.c", "        if (after) once_more(&x.by, after);\n", ""),
    ("once more has the same number after any ledger", "pq/pq.c", "store64be(b + 32, after);\n    sha256(by->request, b, 40);", "store64be(b + 32, 1);\n    sha256(by->request, b, 40);"),
    ("once more forgets what is asked for", "pq/pq.c", "    copy(b, by->request, 32); store64be(b + 32, after);", "    zero(b, 32); store64be(b + 32, after);"),
    ("once more always has a new number", "pq/pq.c", "    sha256(by->request, b, 40);", "    sha256(by->request, b, 40); sys_random(by->request, 32);"),
    ("anybody can work the number out", "pq/pq.c", 'k.seed, "bare permission"', '(const u8[32]){0}, "bare permission"'),
    ("a ledger that is missing is not asked for", "src/client.c", "broadcast(c, MSG_GET_SCP_STATE, ", "if (false) broadcast(c, MSG_GET_SCP_STATE, "),
    ("a clock that is fast is the end", "src/client.c", "if (last && now_ms() > came + LIVE_MS) return true;", ""),
    ("any ledger is taken for one that just closed", "src/client.c", "if (last && now_ms() > came + LIVE_MS) return true;", "if (last) return true;"),
    ("starts from a ledger that is too old", "src/client.c", "v->close_time + 5 >=", "v->close_time + 7 >="),
    ("second form not known", "src/client.c", "by && form <= 3", "by && form <= 2"),
    ("first form not known", "src/client.c", "u8 form = 2; by", "u8 form = 3; by"),
    ("others not noticed beforehand", "src/client.c", "if (all > ours) c->elsewhere = slot;", ""),
    ("others not noticed on the way", "src/client.c", 'if (deliveries(set, "W", p->by, p->max_ledger) > mine) r->elsewhere = slot;', ""),
    ("own one counts as somebody else's", "src/client.c", "> mine) r->elsewhere", "> 0) r->elsewhere"),
    ("stops looking one ledger early", "src/client.c", "slot < window_end(r->ledger) && !r->elsewhere", "slot + 1 < window_end(r->ledger) && !r->elsewhere"),
    ("own earlier one not recognized", "src/client.c", "by ? o->delivers != 0 :", "by ? false :"),
    ("only the first is counted", "src/walk.c", "&& !s->count++) s->found", "&& !s->count && (s->count = 1)) s->found"),
    ("a lost sequence number is the end", "src/client.c", "r->dead = !p->by || mine;", "r->dead = true;"),
    ("an own earlier try is somebody else", "src/client.c", 'other ? deliveries(e, "T", p->by, p->max_ledger) : ours == PRESENT;', "ours == PRESENT;"),
    ("an own earlier try does not end it", "src/client.c", "r->dead = !p->by || mine;", "r->dead = !p->by;"),
    ("deliver: sends although it was sent", "src/run.c", "before = same_request(&LINE, &TX, by, since);", "before = null;"),
    ("deliver: says new although it was not", "src/run.c", 'known yet\\n");\n        return !before;', 'known yet\\n");\n        return true;'),
    ("deliver: says new when proven, although it was not", "src/run.c", "&t)) return !before;", "&t)) return true;"),
    ("deliver: does not wait although it failed", "src/run.c", "else if (say(known, &t)) return !before;", "else { say(known, &t); if (known == RESULT_OK) return !before; }"),
    ("deliver: goes on although it failed", "src/run.c", "if (known == RESULT_OK) sys_exit(1);", ""),
    ("deliver: waits although it worked", "src/run.c", "else if (say(known, &t)) return !before;", "else say(known, &t);"),
    ("deliver: takes what came of the last one for this one's", "src/run.c", "bool more = false; result_status known", "bool more = false; static result_status known"),
    ("deliver: asks the store once", "src/run.c", "if (s == RESULT_OK || now_ms() - began >= PROOF_MS) return s;", "return s;"),
    ("a failure is a success", "src/run.c", "return !r->code;", "return true;"),
    ("deliver: not proven counts as done", "src/run.c", "        unproven = true;\n", ""),
    ("deliver: may still be included counts as over", "src/run.c", "stop(UNSURE, problem);", "die(problem);"),
    ("the header can be any", "src/store.c", "if (!equal(h, header_hash, 32)) return RESULT_BAD;", ""),
    ("the results can be any", "src/store.c", "r.bad || !equal(h, want, 32) ?", "r.bad ?"),
    ("the events can be any", "src/store.c", "if (!equal(h, t.success_hash, 32)) return false;", ""),
    ("events of failed calls count", "src/store.c", "if (!equal(t.success_hash, none, 32)) {", "{ if (equal(t.success_hash, none, 32)) goto see; see:;"),
    ("any contract's transfer is XLM", "src/store.c", "!equal(r_hash(&e), m->token, 32)", "!r_hash(&e)"),
    ("paying oneself brings money", "src/store.c", "ours[0] != ours[1]", "(ours[0] || ours[1])"),
    ("only half of an amount is read", "src/store.c", "kind != SCV_I128 || r_u64(&e)", "kind != SCV_I128 || (r_u64(&e) && false)"),
    ("what the network says is taken for the contract", "src/store.c", "m->token, 32) || r_u32(&e) != 1 ||", "m->token, 32) || (r_u32(&e) != 1 && false) ||"),
    ("any event is a transfer", "src/store.c", ' || !equal(name, "transfer", 8)', ""),
    ("fee bumps are not looked into", "src/store.c", "if (load32be(hash + 40) == 1) hash += 44;", ""),
    ("the file can be another ledger's", "src/store.c", "r_u32(&r) != ledger || r_u32(&r) != ledger ||", "!r_u32(&r) || !r_u32(&r) ||"),
    ("deliver: does not wait for the end", "src/run.c", "bool saw = outlast(&LINE, by, &r);", "bool saw = true;"),
    ("deliver: a thief later is not told", "src/run.c", "            if (r.elsewhere) by_somebody_else(r.elsewhere);\n            if (!saw)", "            if (!saw)"),
    ("deliver: not having seen is not told", "src/run.c", 'if (!saw) stop(', 'if (false) stop('),
    ("a ledger that was dropped counts", "src/client.c", "    if (!v.empty) {", "    if (true) {"),
    ("a ledger that was dropped counts beforehand", "src/client.c", "if (!final_value(c, slot)->empty) missing", "missing"),
    ("a ledger that was dropped counts afterwards", "src/client.c", "        if (v.empty) continue;\n", ""),
    ("too little: never again", "src/run.c", "t.too_little && p.doubled < 3)", "false)"),
    ("too little: again for ever", "src/run.c", "t.too_little && p.doubled < 3)", "t.too_little)"),
    ("too little: again with the same", "src/run.c", "else p.doubled++; since", "since"),
    ("too little: the one that failed counts as sent", "src/run.c", "since = r.ledger; ", ""),
    ("too little: any failure is that", "src/store.c", "out->code && (call ?", "out->code && (true || call ?"),
    ("too little: dearer rent is not that", "src/store.c", "how == -3 || how == -5", "how == -3"),
    ("too little: rent that is not enough is not that", "src/store.c", "(op == OP_EXTEND || op == OP_RESTORE) && (how", "false && (how"),
    ("too little: any operation can say so", "src/store.c", "(op == OP_EXTEND || op == OP_RESTORE) && (how", "(how"),
    ("too little: offers the same fee again", "src/tx.c", "RESTORE_FEE) << p->doubled; }", "RESTORE_FEE); }"),
    ("too little: reads no more than before", "src/tx.c", "(r->disk_read_bytes + more) << p->doubled", "(r->disk_read_bytes + more)"),
    ("too little: writes no more than before", "src/tx.c", "(r->write_bytes + more) << p->doubled", "(r->write_bytes + more)"),
    ("what a call declares about itself makes it another request", "src/client.c", "    if (op == OP_EXTEND || op == OP_RESTORE) walk", "    if (op) walk"),
    ("what a renewal is about does not matter", "src/client.c", "    if (op == OP_EXTEND || op == OP_RESTORE) walk", "    if (false) walk"),
    ("what is asked for does not matter", "src/client.c", 'walk(&e, "*q");', ""),
    ("archived: never again", "src/run.c", "t.archived ? !p.restore :", "t.archived ? false :"),
    ("archived: again for ever", "src/run.c", "t.archived ? !p.restore :", "t.archived ? true :"),
    ("archived: again without it", "src/run.c", "if (t.archived) p.restore = true; else p.doubled++;", "p.doubled++;"),
    ("archived: any failure is that", "src/store.c", "out->code && call && how == -4;", "out->code != 0;"),
    ("too little: any earlier try will do", "src/client.c", "since = o->ledger; }", "}"),
    ("the payer's key stays in memory", "src/run.c", "        wipe(&k, sizeof k);\n        if (!built)", "        if (!built)"),
    ("the payer's key stays in memory from the start", "src/run.c", "copy(p.source, k.pub, 32); wipe(&k, sizeof k);", "copy(p.source, k.pub, 32);"),
    ("the owner's key stays in memory", "pq/pq.c", "    wipe(&key.key, sizeof key - sizeof key.pub); ", ""),
    ("the owner's key stays in memory from the start", "pq/pq.c", " wipe(&key, sizeof key);\n    sha256(m->code", "\n    sha256(m->code"),
    ("a key file's text stays in memory", "src/run.c", "    wipe(text, sizeof text); wipe(seed, sizeof seed);\n}\n// step:", "}\n// step:"),
    ("no answer counts as not published", "src/store.c", "status == 404 ?", "true ?"),
    ("not published counts as no answer", "src/store.c", "status == 404 ?", "false ?"),
    ("keys: the one that signs is left out", "pq/pq.c", "return w_keys(&x->args, ids, n + 1)", "return w_keys(&x->args, ids + 1, n)"),
    ("keys: one of the others is left out", "pq/pq.c", "return w_keys(&x->args, ids, n + 1)", "return w_keys(&x->args, ids, n ? n : 1)"),
    ("keys: not in order", "pq/pq.c", "k && !after(ids[k], ids[k - 1]); k--", "false; k--"),
    ("keys: the last one is not asked for", "pq/pq.c", "keys_of(&x, &m, others, (u32)argc - 3)", "keys_of(&x, &m, others, argc > 3 ? (u32)argc - 4 : 0)"),
    ("keys: all are read into one place", "pq/pq.c", "strkey_decode(others[a - 3], STRKEY_HASH", "strkey_decode(others[0], STRKEY_HASH"),
    ("keys: a wrong list is sent all the same", "pq/pq.c", 'die("name every key once', 'print("name every key once'),
    ("keys: two changes can count at once", "pq/pq.c", "one ? 0 : w.len", "w.len"),
    ("keys: something else is signed", "pq/pq.c", "w_u32(&s, 10);", "w_u32(&s, 9);"),
    ("keys: good for longer", "pq/pq.c", "last = p->max_ledger - 1;", "last = p->max_ledger + 100;"),
    ("keys: a file's second line is not looked at", "pq/pq.c", "told(at, whose) ? at : null", "null"),
    ("keys: a damaged second line does not matter", "pq/pq.c", "if (more && !strkey_decode(", "if (more && strkey_decode("),
    ("tokens: short codes are taken for long ones", "pq/pq.c", "room = n > 4 ? 12 : 4;", "room = 12;"),
    ("tokens: long codes are taken for short ones", "pq/pq.c", "n > 4 ? 2 : 1; copy", "1; copy"),
    ("tokens: any letter will do", "pq/pq.c", "(s[i] >= '0' && s[i] <= '9')) return false;", "(s[i] >= '0' && s[i] <= '9')) {}"),
    ("tokens: XLM is sent instead", "pq/pq.c", 'else if (!send) token_xlm(', 'else if (true) token_xlm('),
    ("tokens: the issuer is taken for a holder", "pq/pq.c", "    if (issuer) return;", "    if (issuer && false) return;"),
    ("tokens: a new holder's entry is not prepared", "pq/pq.c", "if (t->kind == ASSET && x->to.is_contract) {", "if (false) {"),
    ("tokens: the code is not named", "pq/pq.c", "w_code_key(footprint_add(f, false), TOKEN); r->", "r->"),
    ("tokens: balances are looked for under another name", "pq/pq.c", 'w_var(w, "Balance", 7);', 'w_var(w, "Holding", 7);'),
    ("tokens: a trustline is taken for an account", "pq/pq.c", "        if (t->kind == ASSET) w_raw(w, t->asset", "        if (false) w_raw(w, t->asset"),
    ("tokens: a mint is taken for a payment", "pq/pq.c", "if (!x->mint) touch_balance(", "touch_balance("),
    ("tokens: no work to read the code anew", "src/tx.c", "RESTORE_WORK = 250", "RESTORE_WORK = 0"),
    ("tokens: no room to bring the code back", "pq/pq.c", "r->code_bytes = TOKEN_BYTES;", ""),
    ("tokens: too little is declared", "pq/pq.c", "        r->write_bytes += 224;", "        r->write_bytes += 100;"),
    ("tokens: the payer owns what is made", "pq/pq.c", "w_u32(&w, SCV_VEC); w_u32(&w, 1); w_u32(&w, 1); w_holder(&w, &m->at);", "w_u32(&w, SCV_VEC); w_u32(&w, 1); w_u32(&w, 1); w_holder(&w, &m->maker);"),
    ("tokens: what is offered is not enough", "pq/pq.c", "FEE = 1000000 }", "FEE = 10000 }"),
    ("tokens: rent for a day less", "pq/pq.c", "x->days * 17280 - 1 :", "(x->days - 1) * 17280 - 1 :"),
    ("tokens: no room to bring back all the code", "pq/pq.c", "4096 + (x->maker ? TOKEN_BYTES : 0)", "4096"),
    ("swap: the payment inside is not agreed to", "pq/pq.c", "x->swap ? &x->pays : null", "null"),
    ("swap: any price will do", "pq/pq.c", "w_u64(w, (u64)least);", "w_u64(w, 1);"),
    ("swap: the pool is only read", "pq/pq.c", "footprint_add(f, true), POOL.key", "footprint_add(f, false), POOL.key"),
    ("swap: the payer gets what comes out", "pq/pq.c", "    w_holder(w, &m->at); w_u32(w, SCV_U64);", "    w_holder(w, &m->maker); w_u32(w, SCV_U64);"),
    ("swap: no room to bring its code back", "pq/pq.c", " r->code_bytes = SWAP_BYTES;", ""),
    ("numbers: left out", "pq/pq.c", "numbered ? &number : null", "null"),
    ("numbers: an account is taken for a contract", "src/tx.c", "h->is_contract ? 5 : 2", "5"),
    ("numbers: only half of it", "pq/pq.c", "number = load64be(b + 32);", "number = (u32)load64be(b + 32);"),
    ("keys: one can be there twice", "pq/pq.c", "        if (equal(ids[k], ids[k - 1], 32)) return false;\n", ""),
]
def mutant(a):
    i, (what, file, old, new) = a
    d = f"{DIR}/{i}"
    for t in "src", "pq": shutil.copytree(t, f"{d}/{t}")
    text = swap(open(f"{d}/{file}").read(), (old, new))
    open(f"{d}/{file}", "w").write(text)
    if what.startswith(("tokens", "once more", "swap", "numbers")): cc(f"{d}/probe", f"{d}/pq/probe.c"); return what, [n for n, w in (("commands", lambda: commands(d)), ("host", lambda: not host(f"{d}/probe", True))) if w()][:1]
    if what.startswith("keys"): cc(f"{d}/probe", f"{d}/pq/probe.c"); return what, [n for n, w in (("lists", lists(f"{d}/probe")), ("commands", commands(d))) if w]
    return what, games(d)[0]
def mutants():
    only = os.environ.get("ONLY", "")                                           # those with this in their description
    with concurrent.futures.ThreadPoolExecutor(10) as pool: results = list(pool.map(mutant, [m for m in enumerate(MUTANTS) if only in m[1][0]]))
    for what, noticed in results: print(f"  noticed by {' and '.join(noticed)}: {what}" if noticed else f"  MISSED: {what}")
    return all(n for _, n in results)


shutil.rmtree(DIR, ignore_errors=True); os.makedirs(DIR)
attacks.prepare(["pq"])
cc(PROBE, "pq/probe.c")
for t in "src", "pq": shutil.copytree(t, f"{DIR}/now/{t}")
attacks.ACCOUNT = bytes.fromhex(out(PROBE, "00" * 32).stdout.split()[2])        # the maker's, as the client has it
good = True
for name in sys.argv[1:] or ["contract", "client", "host", "games", "mutants"]:
    if name == "games":
        wrong, text = games(f"{DIR}/now")
        if wrong: print("\n".join(l for l in text.split("\n") if "FAIL" in l or "twice" in l))
        print(f"  {text.count('ok    ')} checks against liars, {len(re.findall('ok    whole', text))} of them on whole commands")
        ok = not wrong
    elif name == "contract": ok = not subprocess.run([sys.executable, "pq/attacks.py", "pq", "bytes"], env={**os.environ, "ATTACKS": os.environ["ATTACKS"] + "-bytes"}).returncode
    else: ok = {"client": client, "host": host, "mutants": mutants}[name]()
    print("ok    " if ok else "FAIL  ", name, flush=True); good &= ok
print("all passed" if good else "FAILED")
sys.exit(not good)
