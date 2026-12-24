#!/usr/bin/env python3
"""What bare sends, applied by the real Stellar Core: deposits, swaps and batches from both wallets, and renew.

Does `bare renew` bring archived contracts back, and does it keep them alive?

Testnet takes a week to archive a contract. This starts a network of one validator with ledgers of one second and rent for
100, builds bare for that network, lets everything expire and brings it back. It needs a container program (Apple's
`container`, or RUN=docker on Linux) and takes about six minutes, most of it waiting for rent to run out.
"""
import base64, concurrent.futures, functools, hashlib, http.server, json, os, random, re, shutil, subprocess, sys, threading, time, urllib.parse, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)
RUN = os.environ.get("RUN", "container").split()
IMAGE = "docker.io/stellar/stellar-core:30.0.0-3642.0e49751aa.noble"
NAME, DIR, PASS, LIFE = "bare-archival", os.path.join(ROOT, "build/archival"), "bare archival test", 180


def crc16(b):
    c = 0
    for x in b:
        c ^= x << 8
        for _ in range(8): c = (c << 1 ^ (0x1021 if c & 0x8000 else 0)) & 0xffff
    return c.to_bytes(2, "little")


def strkey(version, b): return base64.b32encode((d := bytes([version << 3]) + b) + crc16(d)).decode().rstrip("=")
def raw(s): return base64.b32decode(s + "=" * (-len(s) % 8))[1:33]
def run(*a, **k): return subprocess.run(a, capture_output=True, text=True, **k)
def ip(): return open(DIR + "/ip").read().split()[0]
def get(node, path, text=False):
    r = urllib.request.urlopen(f"http://{ip()}:{dict(a=11626, b=11636)[node]}/{path}", timeout=5).read()
    return r if text else json.loads(r)
def wait(done, seconds=90):
    end = time.time() + seconds
    while time.time() < end:
        try:
            if done(): return
        except (OSError, ValueError, KeyError, IndexError): pass
        time.sleep(0.5)
    sys.exit("waited too long")


CONFIG = '''
NETWORK_PASSPHRASE="%s"
LOG_FILE_PATH=""
FAILURE_SAFETY=0
UNSAFE_QUORUM=true
ARTIFICIALLY_ACCELERATE_TIME_FOR_TESTING=true
TESTING_SOROBAN_HIGH_LIMIT_OVERRIDE=true
TESTING_MINIMUM_PERSISTENT_ENTRY_LIFETIME=%d
OVERRIDE_EVICTION_PARAMS_FOR_TESTING=true
TESTING_STARTING_EVICTION_SCAN_LEVEL=1
TESTING_EVICTION_SCAN_SIZE=1000000
MAX_SLOTS_TO_REMEMBER=40
PUBLIC_HTTP_PORT=true
NODE_SEED="%s"
[QUORUM_SET]
THRESHOLD_PERCENT=100
VALIDATORS=["%s"]
''' % (PASS, LIFE, "%s", "%s")
# A validator does not answer questions about the ledger, so a second node follows it and does.
VALIDATOR = '''
NODE_IS_VALIDATOR=true
HTTP_PORT=11626
PEER_PORT=11625
DATABASE="sqlite3:///tmp/a.db"
BUCKET_DIR_PATH="/tmp/a"
'''
FOLLOWER = '''
NODE_IS_VALIDATOR=false
HTTP_PORT=11636
HTTP_QUERY_PORT=11627
PEER_PORT=11635
KNOWN_PEERS=["127.0.0.1:11625"]
DATABASE="sqlite3:///tmp/b.db"
BUCKET_DIR_PATH="/tmp/b"
'''
HISTORY = '''
[HISTORY.local]
get="cp /p/history/{0} {1}"
'''


def start():
    """One validator, and bare built to talk to it."""
    shutil.rmtree(DIR, ignore_errors=True)
    os.makedirs(DIR + "/history")
    node = hashlib.sha256(b"the only validator").digest()
    open(DIR + "/node", "w").write(strkey(18, node) + "\n")
    pub = raw(run("build/bare", "address", DIR + "/node").stdout.strip())
    follower = strkey(18, hashlib.sha256(b"the one that watches").digest())
    open(DIR + "/a.cfg", "w").write(VALIDATOR + CONFIG % (strkey(18, node) + " self", "$self") + HISTORY + 'put="cp {0} /p/history/{1}"\nmkdir="mkdir -p /p/history/{0}"\n')
    open(DIR + "/b.cfg", "w").write(FOLLOWER + CONFIG % (follower, strkey(6, pub)) + HISTORY)
    # The account that owns everything at the start of a network has the hash of the network's name as its secret key.
    open(DIR + "/root", "w").write(strkey(18, hashlib.sha256(PASS.encode()).digest()) + "\n")
    run(*RUN, "rm", "-f", NAME)
    r = run(*RUN, "run", "-d", "--name", NAME, "--platform", "linux/amd64", "-v", DIR + ":/p", "--entrypoint", "sh", IMAGE, "-c",
            "hostname -I > /p/ip; cd /tmp; core() { stellar-core --conf /p/$1.cfg $2 $3 > /p/$1-$2.log 2>&1; }; core b new-db; core a new-db; core a new-hist local; core b run & core a run")
    assert r.returncode == 0, r.stderr
    wait(lambda: get("a", "info")["info"]["ledger"]["num"] > 3)
    for what, key, value in [("protocolversion", "version", 30), ("maxsorobantxsetsize", "maxSorobanTxSetSize", 100)]: # a network starts at protocol 0
        get("a", f"upgrades?mode=set&upgradetime={time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())}&{what}={value}", text=True)
        wait(lambda: get("b", "info")["info"]["ledger"].get(key) == value, 20)
    start = now()
    wait(lambda: now() > start + 20)                            # bare looks back up to 15 of these ledgers, and those of protocol 0 have another format
    shutil.copytree("src", DIR + "/src")
    t = open(DIR + "/src/consensus.c").read()
    a, b = t.index("static const network TESTNET"), t.index("}};", t.index("static const network TESTNET"))
    b = t.index(";", t.index("}};", a) + 2) + 1
    here = ", ".join(str(x) for x in pub)
    t = t[:a] + f'static const network TESTNET = {{"local", "{PASS}", "127.0.0.1", "", 11625, 21628, 1, 1, {{{{"{ip()}", {{{here}}}}}}}}};' + t[b:]
    open(DIR + "/src/consensus.c", "w").write(t)
    t = open(DIR + "/src/archive.c").read()                     # ledgers this fast are published every 8 instead of every 64
    assert t.count("ledger | 63") == 2
    open(DIR + "/src/archive.c", "w").write(t.replace("ledger | 63", "ledger | 7"))
    flags = re.search(r'^FLAGS="?([^"\n]*)', open("build.sh").read(), re.M)[1].split()
    t = open(DIR + "/src/pay.c").read()                         # reading an entry costs 59,052 instructions on a new network, and 331 where validators voted for it
    t2 = open(DIR + "/src/pq.c").read()                         # nor the makers of the quantum-safe wallets. Here the first account does
    a = t2.index("static const holder MADE_THE_MAKERS = {")
    first = ", ".join(str(x) for x in raw(run("build/bare", "address", DIR + "/root").stdout.strip()))
    open(DIR + "/src/pq.c", "w").write(t2[:a] + "static const holder MADE_THE_MAKERS = {false, {" + first + t2[t2.index("}};", a):])
    for limit in "550000", "700000":                  # to pay, and to create a wallet
        assert t.count(f".instructions = {limit}") == 1
        t = t.replace(f".instructions = {limit}", ".instructions = 2000000")
    open(DIR + "/src/pay.c", "w").write(t)
    t = open(DIR + "/src/client.c").read()                      # and what counts as the newest ledger is at most 7 seconds old, which is 7 of these
    assert t.count("close_time + 7") == 1
    open(DIR + "/src/client.c", "w").write(t.replace("close_time + 7", "close_time + 1"))
    t = open(DIR + "/src/main.c").read()                        # on a new network, nobody has created XLM's contract yet
    last = "    print(USAGE);\n    return 2;\n}"
    assert t.count(last) == 1
    open(DIR + "/src/main.c", "w").write(t.replace(last, """
    do {
        static footprint f;
        ready(&p);
        writer *w = tx_begin(&T, net, &p, 5000000, OP_INVOKE_HOST_FUNCTION);
        footprint_begin(&f); w_instance_key(footprint_add(&f, true), xlm);
        w_u32(w, 1); w_u32(w, 1); w_u32(w, 0); w_u32(w, 1); w_u32(w, 0); // create a contract, from an asset, XLM, with the built-in code
        w_soroban_data(w, &f, &(tx_resources){.instructions = 3000000, .write_bytes = 1024, .fee = 5000000});
        tx_sign(&T, &k);
    } while (!sent(&p, &r, &earlier));
    return finish(&p, &r, earlier);
}"""))
    quiet = type("quiet", (http.server.SimpleHTTPRequestHandler,), {"log_message": lambda *a: None})
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 21628), functools.partial(quiet, directory=DIR + "/history"))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    r = run("clang", *flags, "-Wl,-dead_strip", "-o", DIR + "/bare", DIR + "/src/main.c")
    assert r.returncode == 0, r.stderr


def word(n): return n.to_bytes(4, "big")
def contract(c): return word(6) + word(1) + raw(c)
def code_key(h): return word(7) + bytes.fromhex(h)
def instance_key(c): return contract(c) + word(20) + word(1)
def balance_key(xlm, c): return contract(xlm) + word(16) + word(1) + word(2) + word(15) + word(7) + b"Balance\0" + word(18) + word(1) + raw(c) + word(1)
def deposit_key(vault, g): return contract(vault) + word(18) + word(0) + word(0) + raw(g) + word(1)


def ask(what, keys):
    body = "&".join("key=" + urllib.parse.quote(base64.b64encode(k).decode(), safe="") for k in keys).encode()
    return json.load(urllib.request.urlopen(f"http://{ip()}:11627/{what}", body, timeout=5))
def states(keys): return [e["state"] for e in ask("getledgerentry", keys)["entries"]]
def until(keys): return [e.get("liveUntilLedgerSeq", 0) for e in ask("getledgerentry", keys)["entries"]]
def now(): return get("b", "info")["info"]["ledger"]["num"]


failed = []
def check(what, ok, more=""):
    print(("ok    " if ok else "WRONG ") + what, more if not ok else "", flush=True)
    if not ok: failed.append(what)


def bare(*a, key="root"):
    """Runs a command that sends something. Returns what it printed and the ledger of its last transaction."""
    r = run(DIR + "/bare", a[0], f"{DIR}/{key}", *map(str, a[1:]))
    ledgers = re.findall(r"included in ledger (\d+)", r.stdout)
    if r.returncode or not ledgers: sys.exit(f"{a}: {r.stdout}{r.stderr}")
    wait(lambda: now() >= int(ledgers[-1]), 10)
    return r.stdout, int(ledgers[-1])
def outcome(out):
    """What the archive says about each transaction in there: the operation's code, 0 if it succeeded."""
    codes = []
    for args in re.findall(r"bare result (.*)", out):
        def done():
            nonlocal r
            r = run(DIR + "/bare", "result", *args.split())
            return "not published yet" not in r.stderr
        r = None
        wait(done, 30)
        m = re.search(r"operation code (-?\d+)", r.stdout)
        codes.append(0 if r.stdout.startswith("succeeded") else int(m[1]) if m else r.stdout + r.stderr)
    return codes


def make_vault(key, token="xlm"):
    """setup.wasm stores the token and turns into the vault."""
    setup, h = (hashlib.sha256(open(f"build/{n}.wasm", "rb").read()).hexdigest() for n in ("setup", "vault"))
    bare("upload", "build/vault.wasm", key=key)
    out = bare("deploy", setup, h, "+code:" + h, "hex:" + h, token, "void", key=key)[0]
    return re.search(r"contract (C\w+)", out)[1], h, out


def xlm(who):
    e = ask("getledgerentry", [balance_key(XLM, who)])["entries"][0]
    return int.from_bytes(re.search(rb"amount\0\0\0\0\0\x0a(.{16})", base64.b64decode(e["entry"]), re.S)[1], "big") if "entry" in e else 0


def twice(kind, stranger, *senders):
    """Two accounts send for the same wallet at the same moment. Two payments are two, and the same payment is one, whoever sends it."""
    w = run(DIR + "/bare", "address", DIR + "/root", kind).stdout.strip()
    def pay(sender, n): return run(DIR + "/bare", "pay", f"{DIR}/{sender}", stranger, str(n), f"{kind}:{DIR}/root")
    def at_once(*amounts):
        """What they printed, and how much less there is in the wallet once a ledger more has closed."""
        before = xlm(w)
        with concurrent.futures.ThreadPoolExecutor(2) as pool: outs = list(pool.map(pay, senders, amounts))
        ledger = now()
        wait(lambda: now() > ledger + 1)
        return outs, before - xlm(w)
    outs, paid = at_once(101, 102)
    check(f"two accounts make two payments from one {kind} wallet at once", paid == 203 and all(o.returncode == 0 and "nobody did" in o.stdout for o in outs), (paid, outs))
    outs, paid = at_once(103, 103)
    told = ["somebody else sent what this wallet signed," in o.stdout and o.returncode == 1 for o in outs]
    check(f"two accounts make the same payment from one {kind} wallet at once, and it is made once", paid == 103, (paid, outs))
    check("and whoever could be wrong about it is told", any(told) and all(t or outcome(o.stdout) == [0] for t, o in zip(told, outs)), outs)
    ledger = now()
    wait(lambda: now() > ledger + 10)
    # Once more on purpose is a new payment. The same command again while that one is still looking is not.
    before = xlm(w)
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        first = pool.submit(pay, senders[0], 103)
        wait(lambda: xlm(w) < before)
        outs = [pay(senders[0], 103), first.result()]
    ledger = now()
    wait(lambda: now() > ledger + 1)
    paid = before - xlm(w)
    check("the same payment later is a new one, and repeated at once it is not", paid == 103 and outs[1].returncode == 0 and "already included" in outs[0].stdout, (paid, outs))


def trade(root):
    """Deposits and swaps, sent by bare from an account, from the wallets, and by another contract."""
    hashed, wallet = (w[0] for w in map(make_wallets("root").get, ("hash", "pq")))
    h = {n: hashlib.sha256(open(f"build/{n}.wasm", "rb").read()).hexdigest() for n in ("coin", "vault", "pool", "batch")}
    c, later = {}, []                                           # the archive is asked at the end, because its answer takes some seconds
    for n, args in ("coin", ["+data:me", "me", "i128:1000000000", "true"]), ("pool", ["xlm", "COIN", "me"]), ("batch", []):
        bare("upload", f"build/{n}.wasm")
        out = bare("deploy", h[n], "-", *(c["coin"] if a == "COIN" else a for a in args))[0]
        c[n] = re.search(r"contract (C\w+)", out)[1]
        later.append((f"{n} is created", out, 0))
    c["vault"], _, out = make_vault("root")
    later.append(("vault is created", out, 0))
    def coins(*who): return [f"+contract:{c['coin']}:{h['coin']}", *("+data:" + w for w in who)]
    def xlms(*who): return ["+xlm", *("+balance:" + w for w in who)]
    def coin(who):
        e = ask("getledgerentry", [contract(c["coin"]) + (word(18) + (word(1) if who[0] == "C" else word(0) * 2) + raw(who)) + word(1)])["entries"][0]
        return int.from_bytes(base64.b64decode(e["entry"])[-20:-4], "big") if "entry" in e else 0
    def sees(what, call, change, key="root", code=0):
        """Sends a call and compares what everybody has before and after."""
        look = lambda: {(k, w): (coin if k == "coin" else xlm)(w) for k, w in change}
        before = look()
        later.append((what, bare("invoke", *call, key=key)[0], code))
        after = look()
        moved = {k: after[k] - before[k] for k in after}
        check(what, moved == (change if not code else dict.fromkeys(change, 0)), moved)

    fund = [("xlm", 10**7), (c["coin"], 5 * 10**7)]                # both sides at once: with one side empty, the other is free for anybody
    sees("an account funds both sides of the pool in one batch", [c["batch"], h["batch"], "", *xlms(root, c["pool"]), *coins(root, c["pool"]),
         "[" + ",".join(f"[{t},sym:transfer,[{root},{c['pool']},i128:{n}]]" for t, n in fund) + "]", *(x for t, n in fund for x in ("--", t, "transfer", root, c["pool"], f"i128:{n}"))],
         {("coin", root): -5 * 10**7, ("coin", c["pool"]): 5 * 10**7, ("xlm", c["pool"]): 10**7})
    v = [c["vault"], h["vault"]]
    for who, sign in (hashed, "sign:hash"), (wallet, "sign:pq"), (root, "sign"):
        for what, n in ("deposit", 7000), ("withdraw", 3000):
            inside = ["--", "xlm", "transfer", who, c["vault"], f"i128:{n}"] if what == "deposit" else []
            change = {("xlm", c["vault"]): n if inside else -n} | ({("xlm", who): -n if inside else n} if who != root else {})
            sees(f"{what} from {'an account' if who == root else 'the wallet ' + sign[5:]}", [*v, what, *xlms(who, c["vault"]), f"+data:{who}", sign, who, f"i128:{n}", *inside], change)
    p = [c["pool"], h["pool"], "swap", *xlms(wallet, c["pool"]), *coins(wallet, c["pool"]), "sign:pq", wallet]
    sees("the wallet swaps XLM for coins", [*p, "xlm", "i128:1000000", "i128:4500000", "--", "xlm", "transfer", wallet, c["pool"], "i128:1000000"], {("xlm", wallet): -1000000, ("coin", wallet): 4500000, ("xlm", c["pool"]): 1000000, ("coin", c["pool"]): -4500000})
    sees("and back", [*p, c["coin"], "i128:4500000", "i128:980000", "--", c["coin"], "transfer", wallet, c["pool"], "i128:4500000"], {("xlm", wallet): 980000, ("coin", wallet): -4500000, ("xlm", c["pool"]): -980000, ("coin", c["pool"]): 4500000})
    sees("a swap that takes too much is refused", [*p, "xlm", "i128:1000000", "i128:4600000", "--", "xlm", "transfer", wallet, c["pool"], "i128:1000000"], {("xlm", wallet): 0, ("coin", wallet): 0, ("xlm", c["pool"]): 0, ("coin", c["pool"]): 0}, code=-2)
    for what, out, code in later:
        if (got := outcome(out)) != [code]: check(f"the outcome of: {what}", False, got)


def account(name, funds=10**11):
    key = run(DIR + "/bare", "keygen", f"{DIR}/{name}").stdout.strip()
    bare("create", key, funds, key="root")
    return key
def named(kind): return [kind] if kind != "pq" else []            # what bare takes if nothing is said
def make_wallets(key):
    """One of each kind, with some XLM: address, hash of the code, and the entries that make it up."""
    wallets = {}
    for kind in "hash", "pq":
        w = re.search(r"wallet (C\w+)", bare("wallet", *named(kind), key=key)[0])[1]
        bare("pay", w, 5 * 10**7, key=key)
        h = hashlib.sha256(open(f"build/{kind}.wasm", "rb").read()).hexdigest()
        wallets[kind] = (w, h, [code_key(h), instance_key(w)])
    return wallets


def rent(me, stranger):
    """Lets everything expire, brings it back, and checks the exact ledger it is now paid for until."""
    xlm, wallets, send = XLM, make_wallets("owner"), functools.partial(bare, key="owner")
    vault, vault_hash, _ = make_vault("owner")
    moves = ["+xlm", "+data:me", "+balance:me", f"+balance:{vault}", "sign"]
    paid = send("invoke", vault, vault_hash, "deposit", *moves, "me", "i128:700", "--", "xlm", "transfer", "me", vault, "i128:700")[0]
    held = [code_key(vault_hash), instance_key(vault), deposit_key(vault, me)]
    everything = [k for w in wallets.values() for k in w[2]] + held
    before = ask("getledgerentry", everything)["entries"]
    check("two wallets, a vault and a deposit exist", states(everything) == ["live"] * 7, states(everything))
    check("a deposit from an account succeeded", outcome(paid) == [0], outcome(paid))

    wait(lambda: states(everything) == ["archived"] * 7 and not ask("getledgerentryraw", everything).get("entries"), LIFE + 60)
    print(f"ledger {now()}: the rent has run out, and all of it has been moved to the archive", flush=True)
    for kind in wallets:
        check(f"{kind}: an archived wallet cannot pay", (got := outcome(send("pay", stranger, 5, kind)[0])) == [-4], got)

    for kind, (w, h, keys) in wallets.items():
        out, last = send("renew", 1, *named(kind))
        check(f"{kind}: renew brings it back", outcome(out) == [0, 0], outcome(out))
        check(f"{kind}: and keeps it for a day", until(keys) == [last + 17279] * 2, (last, until(keys)))
        check(f"{kind}: and it pays again", (got := outcome(send("pay", stranger, 6, kind)[0])) == [0], got)
    out, last = bare("renew", 2, vault, vault_hash, "+data:" + me, key="stranger")
    check("a stranger can pay for somebody's vault and deposit", outcome(out) == [0, 0] and until(held) == [last + 2 * 17280 - 1] * 3, (last, until(held)))
    after = ask("getledgerentry", everything)["entries"]
    same = [base64.b64decode(a["entry"])[4:] == base64.b64decode(b["entry"])[4:] for a, b in zip(before, after)] # without the ledger of its last change
    check("everything came back exactly as it was", same == [True] * 7, same)
    out, _ = send("invoke", vault, vault_hash, "withdraw", *moves, "me", "i128:700")
    check("the deposit can be taken out", outcome(out) == [0], outcome(out))

    # Whatever is asked for, in whatever order: nothing gets a shorter life, nothing else changes, and what is missing does no harm.
    dice = random.Random(int(os.environ.get("SEED", 1)))
    life, wrong = dict(zip(everything, until(everything))), []
    balance = {k: balance_key(xlm, wallets[k][0]) for k in wallets}
    life |= dict(zip(balance.values(), until(list(balance.values()))))
    for i in range(12):
        days, kind = dice.choice([1, 2, 3, 30, 90, 179, 180]), dice.choice([*wallets, "vault", "missing"])
        if kind == "vault": args, keys = [vault, vault_hash] + ["+data:" + me] * (i % 2), held[:2 + i % 2]
        elif kind == "missing": args, keys = [vault, "ab" * 32, "+data:7"], held[1:2]
        else: args, keys = named(kind), wallets[kind][2] + [balance[kind]]
        out, last = bare("renew", days, *args, key="owner" if kind in wallets else dice.choice(["owner", "stranger"]))
        if "extend: the same request" not in out:
            for k in keys: life[k] = max(life[k], last + days * 17280 - 1)
        if until(list(life)) != list(life.values()): wrong.append((days, kind, out, until(list(life)), list(life.values())))
    check("12 random renewals did what they should and nothing else", not wrong, wrong[:1])

    start_of_wait = now()
    wait(lambda: now() > start_of_wait + LIFE + 5, LIFE + 30)
    for kind in wallets:
        check(f"{kind}: still pays long after its first rent ran out", (got := outcome(send("pay", stranger, 7, kind)[0])) == [0], got)


def main():
    global XLM
    start()
    XLM = strkey(2, hashlib.sha256(word(8) + hashlib.sha256(PASS.encode()).digest() + word(1) + word(0)).digest())
    bare("create-xlm-contract", "-")
    root = run(DIR + "/bare", "address", DIR + "/root").stdout.strip()
    maker = re.search(r"wasm hash (\w+)", bare("upload", "build/maker.wasm")[0])[1]
    bare("deploy", maker, hashlib.sha256(open("build/hash.wasm", "rb").read()).hexdigest())
    bare("deploy", re.search(r"wasm hash (\w+)", bare("upload", "build/pq.wasm")[0])[1], "-")   # its own maker
    bare("upload", "build/setup.wasm")                          # which creates the vaults
    stranger, thief, owner = account("stranger"), account("thief"), account("owner")
    broken = []
    def part(f, *a):
        try: f(*a)
        except BaseException as e: broken.append(f"{f.__name__}: {e!r} {getattr(e, 'url', '')}")
    both = [threading.Thread(target=part, args=(rent, owner, stranger)), threading.Thread(target=part, args=(trade, root))]
    for x in both: x.start()
    for x in both: x.join()
    for x in "third", "fourth", "fifth", "sixth": account(x)
    for kind in "hash", "pq": bare("renew", 1, kind)       # they have expired by now
    both = [threading.Thread(target=part, args=(twice, "hash", stranger, "third", "fourth")), threading.Thread(target=part, args=(twice, "pq", stranger, "fifth", "sixth"))]
    for x in both: x.start()
    for x in both: x.join()
    for x in broken: check(x, False)
    run(*RUN, "rm", "-f", NAME)
    print("FAILED" if failed else "all passed")
    sys.exit(bool(failed))


main()
