#!/usr/bin/env python3
"""Does `pq renew` bring an archived wallet back, with everything in it, and keep it alive? `pq maker` what makes new ones? And a payment what it needs, also of a token?

Testnet takes a week or more to archive a wallet. This starts a network of one validator, the real Stellar Core, with ledgers of one second and rent
for LIFE of them, builds pq for that network, lets everything expire and brings it back. It needs a container program (Apple's `container`, or
RUN=docker on Linux) and takes about seven minutes, nearly all of it waiting for rent to run out. Never run two at once.
"""
import base64, hashlib, json, os, re, shutil, subprocess, sys, time, urllib.parse, urllib.request

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RUN = os.environ.get("RUN", "container").split()
IMAGE = "docker.io/stellar/stellar-core:30.0.0-3642.0e49751aa.noble"
NAME, DIR, PASS, LIFE = "pq-archival", os.path.abspath("build/pq-archival"), "pq archival test", 100
FLAGS = "-std=c11 -Oz -ffreestanding -nostdinc -fno-stack-protector -Wno-unused-function -Wl,-dead_strip".split()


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


TOKEN = subprocess.run(["wat2wasm", "token/token.wat", "--output=-"], capture_output=True, check=True).stdout
XLM_CONTRACT = "    static const u8 TWEET[] = {" + ", ".join(map(str, TOKEN)) + "};" + """
    if (str_eq(cmd, "token-code")) { deliver("the token's code", payer, null, tx_code, &(code){TWEET, sizeof TWEET}); return 0; }
    if (str_eq(cmd, "create-xlm")) {                             // on a new network, nobody has created XLM's contract yet
        static footprint f; u8 xlm[32]; tx_params p = {.inclusion_fee = 10000}; receipt r; copy(p.source, k.pub, 32); xlm_contract(xlm, net);
        if (!client_open(&LINE, ON) || prepare(&LINE, &p)) die("no network");
        footprint_begin(&f); w_instance_key(footprint_add(&f, true), xlm);
        writer *w = tx_begin(&TX, net, &p, 5000000, OP_INVOKE_HOST_FUNCTION);
        w_u32(w, 1); w_u32(w, 1); w_u32(w, 0); w_u32(w, 1); w_u32(w, 0); // create a contract, from an asset, XLM, with the built-in code
        w_soroban_data(w, &p, &f, &(tx_resources){.instructions = 3000000, .write_bytes = 1024, .fee = 5000000});
        load_key(&k, payer); tx_sign(&TX, &k);
        const char *why = submit(&LINE, &TX, &p, &r);
        if (why) die(why);
        return 0;
    }
"""


def start():
    """One validator, and pq built to talk to it."""
    shutil.rmtree(DIR, ignore_errors=True)
    os.makedirs(DIR + "/history")
    def key(name, seed):
        open(f"{DIR}/{name}", "w").write(strkey(18, seed) + "\n"); os.chmod(f"{DIR}/{name}", 0o600)
        return raw(re.search(r"account (G\w+)", run("build/pq", "address", f"{DIR}/{name}").stdout)[1])
    node, follower = hashlib.sha256(b"the only validator").digest(), hashlib.sha256(b"the one that watches").digest()
    pub, root = key("node", node), key("root", hashlib.sha256(PASS.encode()).digest())   # who owns everything at the start has the hash of the network's name as the secret key
    open(DIR + "/a.cfg", "w").write(VALIDATOR + CONFIG % (strkey(18, node) + " self", "$self") + HISTORY + 'put="cp {0} /p/history/{1}"\nmkdir="mkdir -p /p/history/{0}"\n')
    open(DIR + "/b.cfg", "w").write(FOLLOWER + CONFIG % (strkey(18, follower), strkey(6, pub)) + HISTORY)
    run(*RUN, "rm", "-f", NAME)
    r = run(*RUN, "run", "-d", "--name", NAME, "--platform", "linux/amd64", "-v", DIR + ":/p", "--entrypoint", "sh", IMAGE, "-c",
            "hostname -I > /p/ip; cd /tmp; core() { stellar-core --conf /p/$1.cfg $2 $3 > /p/$1-$2.log 2>&1; }; core b new-db; core a new-db; core a new-hist local; core b run & core a run")
    assert r.returncode == 0, r.stderr
    wait(lambda: get("a", "info")["info"]["ledger"]["num"] > 3)
    for what, name, value in [("protocolversion", "version", 30), ("maxsorobantxsetsize", "maxSorobanTxSetSize", 100)]:  # a network starts at protocol 0
        get("a", f"upgrades?mode=set&upgradetime={time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())}&{what}={value}", text=True)
        wait(lambda: get("b", "info")["info"]["ledger"].get(name) == value, 20)
    begun = now()
    wait(lambda: now() > begun + 20)                            # pq looks back up to 15 of these ledgers, and those of protocol 0 have another format
    for t in "src", "pq": shutil.copytree(t, f"{DIR}/{t}")
    def change(file, *pairs):
        t = open(f"{DIR}/{file}").read()
        for old, new in pairs:
            t, n = re.subn(old, lambda _: new, t, flags=re.S)
            assert n == 1, (old, n)
        open(f"{DIR}/{file}", "w").write(t)
    key_of = lambda k: "{" + ", ".join(map(str, k)) + "}"
    change("src/consensus.c", (r"static const network TESTNET = \{.*?\}\};", f'static const network TESTNET = {{"local", "{PASS}", "127.0.0.1", "/", 11625, 9, 1, 1, {{{{"{ip()}", {key_of(pub)}}}}}}};'))
    change("src/client.c", (r"close_time \+ 7", "close_time + 1"))   # what counts as the newest ledger is at most 7 seconds old, which is 7 of these
    change("src/run.c", (r"\.by = by\}", ".by = by, .restore = RESTORE}"))
    change("pq/pq.c", (r"static const holder MADE_THE_MAKER = \{.*?\}\};", f"static const holder MADE_THE_MAKER = {{false, {key_of(root)}}};"),
           # reading an entry costs 59,052 instructions on a new network, and 331 where validators voted for it
           *[(rf"{n} = \d+", f"{n} = {w}") for n, w in (("ASK_WORK", 6000000), ("FUND_WORK", 2000000), ("MAKE_WORK", 2000000))],
           (r'    \{"maker", ', '    {"create-xlm", "KEYFILE", 1, 0, false, ""},\n    {"token-code", "KEYFILE", 1, 0, false, ""},\n    {"maker", '),
           (r"    const holder me = account_of\(k.pub\);\n    const bool", XLM_CONTRACT + "    const holder me = account_of(k.pub);\n    const bool"))
    global MAKER
    code = hashed("MAKER"); MAKER = [code_key(code), instance_key(strkey(2, hashlib.sha256(word(8) + hashlib.sha256(PASS.encode()).digest() + word(0) * 3 + root + code).digest()))]
    for restore in 0, 1:                                        # nobody publishes these ledgers. The entries themselves tell. So the client cannot find out why something failed, and
        r = run("clang", *FLAGS, "-DPROOF_MS=0", f"-DRESTORE={restore}", "-o", DIR + ["/bin", "/again"][restore], DIR + "/pq/pq.c")   # again sends at once what it would send after that
        assert r.returncode == 0, r.stderr


def word(n): return n.to_bytes(4, "big")
def hashed(name): return hashlib.sha256(bytes(map(int, re.search(name + r"\[\d+\] = \{(.*?)\}", open("pq/pq.c").read(), re.S)[1].replace("\n", "").strip(" ,").split(",")))).digest()
def contract(c): return word(6) + word(1) + raw(c)
def code_key(h): return word(7) + h
def instance_key(c): return contract(c) + word(20) + word(1)
def balance_key(xlm, c): return contract(xlm) + word(16) + word(1) + word(2) + word(15) + word(7) + b"Balance\0" + word(18) + word(1) + raw(c) + word(1)
def holding_key(token, c): return contract(token) + word(18) + word(1) + raw(c) + word(1)
def ask(what, keys):
    body = "&".join("key=" + urllib.parse.quote(base64.b64encode(k).decode(), safe="") for k in keys).encode()
    return json.load(urllib.request.urlopen(f"http://{ip()}:11627/{what}", body, timeout=5))
def entries(keys): return ask("getledgerentry", keys)["entries"]
def states(keys): return [e["state"] for e in entries(keys)]
def until(keys): return [e.get("liveUntilLedgerSeq", 0) for e in entries(keys)]
def now(): return get("b", "info")["info"]["ledger"]["num"]
def holds(key): e = entries([key])[0]; return int.from_bytes(base64.b64decode(e["entry"])[-20:-4], "big") if "entry" in e else 0   # the token's balances are a number and nothing else
def has(key):
    e = entries([key])[0]
    return int.from_bytes(re.search(rb"amount\0\0\0\0\0\x0a(.{16})", base64.b64decode(e["entry"]), re.S)[1], "big") if "entry" in e else 0

failed = []
def check(what, ok, more=""):
    print("ok   " if ok else "WRONG", what, "" if ok else more, flush=True)
    if not ok: failed.append(what)
def pq(*a, with_="/bin"):
    """Sends something. Returns the ledger of its last transaction, once the other node has it."""
    global said
    r = run(DIR + with_, a[0], DIR + "/root", *map(str, a[1:])); said = r.stdout
    ledgers = re.findall(r"in ledger (\d+)", r.stdout)
    if not ledgers: sys.exit(f"{a}: {r.stdout}{r.stderr}")
    wait(lambda: now() >= int(ledgers[-1]), 10)
    return int(ledgers[-1])


def main():
    start()
    r = run(DIR + "/bin", "create-xlm", DIR + "/root")
    assert not r.returncode, r.stdout + r.stderr
    pq("maker")
    pq("wallet"); pq("fund", 10**8); pq("token-code"); pq("token"); pq("mint", 100)
    token = re.search(r"token   (C\w+)", said)[1]
    text = run(DIR + "/bin", "address", DIR + "/root").stdout
    wallet = re.search(r"wallet  (C\w+)", text)[1]
    xlm = strkey(2, hashlib.sha256(word(8) + hashlib.sha256(PASS.encode()).digest() + word(1) + word(0)).digest())
    code = hashed("PQ")
    stranger = strkey(2, bytes([7]) * 32)
    all_, purse, theirs = [code_key(code), instance_key(wallet), balance_key(xlm, wallet)], balance_key(xlm, wallet), balance_key(xlm, stranger)
    coins = holding_key(token, wallet); its = [code_key(hashlib.sha256(TOKEN).digest()), instance_key(token), coins, contract(token) + word(0) + word(0) + word(1)]   # its code, itself, the wallet's balance and who may mint
    check("and a token of the wallet's own, with 100 in it", states(its) == ["live"] * 4 and holds(coins) == 100, (states(its), holds(coins)))
    before = entries(all_)
    check("the code, a wallet and its XLM exist", states(all_) == ["live"] * 3 and has(purse) == 10**8, states(all_))
    mine = all_[:2]                                             # XLM's contract keeps a balance for 30 days whenever it moves, so that one is still there
    wait(lambda: states(mine + its) == ["archived"] * 6 and not ask("getledgerentryraw", mine + its).get("entries"), LIFE + 90)
    print(f"ledger {now()}: the rent has run out, and the wallet and its code have been moved to the archive", flush=True)
    pq("pay", stranger, 5)
    check("an archived wallet cannot pay", has(theirs) == 0 and states(mine) == ["archived"] * 2, states(all_))
    same = lambda: [base64.b64decode(e["entry"])[4:] for e in entries(mine)] == [base64.b64decode(e["entry"])[4:] for e in before[:2]]  # without the ledger of its last change
    pq("pay", stranger, 6, with_="/again")
    check("sent again, it brings the wallet and its code back exactly as they were, and pays somebody who had nothing", same() and has(theirs) == 6 and has(purse) == 10**8 - 6, (states(all_), has(theirs), has(purse)))
    pq("pay", stranger, 8, with_="/again")
    check("and does no harm where nothing is archived", same() and has(theirs) == 14, has(theirs))
    pq("send", token, stranger, 3)
    check("an archived token cannot be sent", states(its) == ["archived"] * 4, states(its))
    pq("send", token, stranger, 4, with_="/again")
    check("sent again, it brings back what it needs of the token, and pays", states(its) == ["live"] * 3 + ["archived"] and holds(coins) == 96 and holds(holding_key(token, stranger)) == 4, (states(its), holds(coins)))
    pq("mint", 5, with_="/again")
    check("and minting brings back who may mint", states(its) == ["live"] * 4 and holds(coins) == 101, (states(its), holds(coins)))
    run(DIR + "/bin", "keygen", DIR + "/second"); run(DIR + "/bin", "keygen", DIR + "/third")
    wallet_at = lambda k: re.search(r"wallet  (C\w+)", run(DIR + "/bin", "address", DIR + k).stdout)[1]
    check("the maker is still in the archive", states(MAKER) == ["archived"] * 2, states(MAKER))
    pq("wallet", DIR + "/second", with_="/again")
    check("sent again, making a wallet brings it back too", states(MAKER) == ["live"] * 2 and states([instance_key(wallet_at("/second"))]) == ["live"], states(MAKER))
    wait(lambda: states(mine + MAKER + its[:1]) == ["archived"] * 5, LIFE + 90)
    print(f"ledger {now()}: all of it has run out once more", flush=True)
    last = pq("renew", 1)
    check("renew brings the wallet back exactly as it was", same(), entries(mine))
    check("and keeps it for a day", until(mine) == [last + 17279] * 2, (last, until(all_)))
    last = pq("maker", 1)
    check("`maker 1` brings the maker and the token's code back for a day", until(MAKER + its[:1]) == [last + 17279] * 3, (last, until(MAKER + its[:1])))
    pq("wallet", DIR + "/third")
    check("and it makes another wallet", states([instance_key(wallet_at("/third"))]) == ["live"])
    pq("pay", stranger, 1)
    check("and the first one pays again", has(theirs) == 15 and has(purse) == 10**8 - 15, (has(theirs), has(purse)))
    pq("renew", 180); far = until(all_); pq("renew", 1)
    check("a shorter time later takes nothing away", until(all_) == far and min(far) > now() + 179 * 17280, (far, until(all_)))
    mark = now()
    wait(lambda: now() > mark + LIFE + 5, LIFE + 60)
    pq("pay", stranger, 7)
    check("it still pays long after its first rent ran out", has(theirs) == 22, has(theirs))


try: main()
finally: run(*RUN, "rm", "-f", NAME)
print("FAILED" if failed else "all passed")
sys.exit(bool(failed))
