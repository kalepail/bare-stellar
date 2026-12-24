#!/usr/bin/env python3
"""Every contract in lang/ that is not legacy, live on Stellar's testnet, sent by build/bare. About ten minutes, and needs the internet.

Creates its own accounts, which friendbot funds, and new instances of nearly everything, so it can be repeated. What should work and what
should be refused is proven from the archive afterwards, and so is what every balance says at the end. Keeps what was printed, the
addresses and a list of all transactions in build/testnet.

What this cannot show: rent running out takes a week there (tests/archival.py), and random or broken contracts belong in the host.
"""
import concurrent.futures, hashlib, os, re, shutil, subprocess, sys, threading, time, traceback, urllib.request

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIR, COMPILER = "build/testnet", "CBHVVZ347CUTKQ6HMDYJNQJHCBCHOUGGWGFU5KUTP5N53OICGRIFTOV6"
ACCOUNTS = "pq", "hash", "coins", "small", "bare", "wire", "other", "thief"
todo, wrong, lock, addresses = [], [], threading.Lock(), {}


def run(*a): return subprocess.run([str(x) for x in a], capture_output=True, text=True)
def digest(name): return hashlib.sha256(open(f"build/{name}.wasm", "rb").read()).hexdigest()
def bad(what, detail):
    with lock: wrong.append(what); print("WRONG", what, detail, flush=True)
def send(what, key, command, *a, codes=(0,), value=None, bare="build/bare"):
    """Sends it, and leaves the outcome of each transaction for later. codes: what the operations' results should be."""
    r = run(bare, command, f"{DIR}/{key}", *a)
    proofs = re.findall(r"bare result (\d+ \w+ \w+)", r.stdout)
    with lock:
        open(f"{DIR}/log", "a").write(f"## {what}\n{r.stdout}{r.stderr}\n")
        print(f"sent  {what}" + "".join(f", {p.split()[0]}" for p in proofs), flush=True)
    if r.returncode or len(proofs) != len(codes): raise RuntimeError(f"{what}: {r.stdout[-600:]}{r.stderr[-300:]}")
    with lock: todo.extend((what, p, c, value) for p, c in zip(proofs, codes))
    return r.stdout
def prove(job):
    what, proof, code, value = job
    for _ in range(80):
        r = run("build/bare", "result", *proof.split(), *([value] if value else []))
        if "could not get that ledger" not in r.stderr: break
        time.sleep(6)
    m = re.search(r"operation code (-?\d+)", r.stdout)
    got = 0 if r.stdout.startswith("succeeded") else int(m[1]) if m else None
    ok = got == code and (not value or "exactly the value" in r.stdout)
    fee = re.search(r"fee charged (\d+)", r.stdout)
    if not ok: bad(what, r.stdout + r.stderr)
    return f"{'ok' if ok else 'WRONG'}\t{what}\t{'succeeded' if code == 0 else 'refused'}{', ' + value[:40] if value else ''}\t{fee and fee[1]}\t{proof.split()[0]}\t{proof.split()[2]}"


def upload(key, *names):
    for n in names: send(f"upload {n}", key, "upload", f"build/{n}.wasm")
def deploy(key, name, *a, by=None, salt="-"):
    """by: the contract that stores something and then turns into this one."""
    out = send(f"create {name}" + (f" through {by}" if by else ""), key, "deploy", digest(by or name), salt, *(["+code:" + digest(name), "hex:" + digest(name)] if by else []), *a)
    c = re.search(r"contract (C\w+)", out)[1]
    addresses[f"{name} ({key})"] = c
    return c
def says(what, key, contract, code, touches, args, value, function="balance"):
    send(what, key, "invoke", contract, code, function, *touches, *args, value=value)
def wallet(key, *kind, bare="build/bare"):
    return re.search(r"wallet (C\w+)", send(f"create the {key} wallet", key, "wallet", *kind, codes=(0, 0), bare=bare))[1]


def trade(kind, me, coin, pool, vault, batch):
    """One wallet with a token, a vault, a pool and a batch of its own."""
    hers, w = me[kind], wallet(kind, kind)
    addresses[f"wallet {kind}"] = w
    send(f"an account pays {kind}", kind, "pay", w, 50000000)
    upload(kind, coin, pool, vault, "setup", *{batch, "batch-signed"})
    if coin == "coin": token = deploy(kind, coin, "+data:me", "me", "i128:1000000000", "true")
    else: upload(kind, "setup-any"); token = deploy(kind, coin, "+data:me", "me", "i128:1000000000", "true", by="setup-any")
    if pool == "pool": p = deploy(kind, pool, "xlm", token, "me")
    else: upload(kind, "setup-pool"); p = deploy(kind, pool, "xlm", token, "me", by="setup-pool")
    v = deploy(kind, vault, "xlm", "void", by="setup")
    b = deploy(kind, batch)
    s = b if batch == "batch-signed" else deploy(kind, "batch-signed")
    xlms = lambda *who: ["+xlm", *("+balance:" + x for x in who)]
    coins = lambda *who: [f"+contract:{token}:{digest(coin)}", *("+data:" + x for x in who)]
    fund = [("xlm", 10000000), (token, 50000000)]
    send(f"fund both sides of {pool} with {batch}", kind, "invoke", b, digest(batch), "", *xlms(hers, p), *coins(hers, p), *(["sign", "me"] if batch == "batch-signed" else []),
         "[" + ",".join(f"[{t},sym:transfer,[{hers},{p},i128:{n}]]" for t, n in fund) + "]", *(x for t, n in fund for x in ("--", t, "transfer", hers, p, f"i128:{n}")))
    held, sign = 50000000, f"sign:{kind}"
    into = [v, digest(vault)]
    send(f"{kind} deposits in {vault}", kind, "invoke", *into, "deposit", *xlms(w, v), "+data:" + w, sign, w, "i128:700000", "--", "xlm", "transfer", w, v, "i128:700000")
    send(f"a stranger tries to take {kind}'s deposit", "thief" if kind == "pq" else "other", "invoke", *into, "withdraw", *xlms(w, v), "+data:" + w, "sign", w, "i128:300000", codes=(-2,))
    send(f"{kind} takes some out of {vault}, sent by another account", "other" if kind == "pq" else "thief", "invoke", *into, "withdraw", *xlms(w, v), "+data:" + w, f"{sign}:{DIR}/{kind}", w, "i128:300000")
    held -= 400000
    swap = [p, digest(pool), "swap", *xlms(w, p), *coins(w, p), sign, w]
    send(f"{kind} swaps XLM for {coin} in {pool}", kind, "invoke", *swap, "xlm", "i128:1000000", "i128:4500000", "--", "xlm", "transfer", w, p, "i128:1000000")
    send(f"{kind} swaps some back", kind, "invoke", *swap, token, "i128:2000000", "i128:400000", "--", token, "transfer", w, p, "i128:2000000")
    send(f"{pool} refuses a swap that takes too much", kind, "invoke", *swap, "xlm", "i128:1000000", "i128:9000000", "--", "xlm", "transfer", w, p, "i128:1000000", codes=(-2,))
    held -= 600000
    pays = [("xlm", 11), (token, 22)]
    send(f"{kind} pays two at once with batch-signed", kind, "invoke", s, digest("batch-signed"), "", *xlms(w, hers), *coins(w, hers), sign, w,
         "[" + ",".join(f"[{t},sym:transfer,[{w},{hers},i128:{n}]]" for t, n in pays) + "]", *(x for t, n in pays for x in ("--", t, "transfer", w, hers, f"i128:{n}")))
    held -= 11
    # One wallet and two senders at the same moment: two payments are two, and the same one is made once.
    def twice(*amounts):
        with concurrent.futures.ThreadPoolExecutor(2) as pool:
            return list(pool.map(lambda a: run("build/bare", "pay", f"{DIR}/{a[0]}", hers, a[1], f"{kind}:{DIR}/{kind}"), zip((kind, "small" if kind == "pq" else "coins"), amounts)))
    for amounts in (101, 102), (103, 103):
        same = amounts[0] == amounts[1]
        outs = twice(*amounts)
        with lock: open(f"{DIR}/log", "a").write(f"## {kind} {amounts}\n" + "".join(o.stdout + o.stderr for o in outs))
        proofs = [re.findall(r"bare result (\d+ \w+ \w+)", o.stdout) for o in outs]
        told = ["somebody else sent what this wallet signed" in o.stdout for o in outs]
        if not same:
            if any(o.returncode for o in outs) or [len(x) for x in proofs] != [1, 1]: bad(f"two payments from {kind} at once", outs)
        elif not any(told): bad(f"nobody was told that the same payment from {kind} was sent twice", outs)
        with lock:
            if not same: todo.extend((f"two accounts pay from {kind} at once", x[0], 0, None) for x in proofs if x)
            print(f"sent  {'the same payment' if same else 'two payments'} from {kind} by two accounts, " + ", ".join(x[0].split()[0] for x in proofs if x), flush=True)
        held -= amounts[0] if same else sum(amounts)
    send(f"{kind} pays an account", kind, "pay", me["other"], 1000, kind)
    held -= 1000
    send(f"a stranger tries to take from {kind}", "thief", "invoke", "xlm", "-", "transfer", "+balance:" + w, "+balance:me", "sign", w, "me", "i128:5", codes=(-2,))
    send(f"renew {kind}", kind, "renew", 8, kind, codes=(0, 0))
    send(f"a stranger renews {vault} and the deposit", "other", "renew", 8, v, digest(vault), "+data:" + w, codes=(0, 0))
    says(f"what {kind} has left", kind, "xlm", "-", ["+balance:" + w], [w], f"i128:{held}")
    says(f"{kind}'s {coin}", kind, token, digest(coin), ["+data:" + w], [w], f"i128:{4500000 - 2000000 - 22}")
    says(f"what {kind} has in {vault}", kind, v, digest(vault), ["+data:" + w], [w], "i128:400000")
    says(f"what {pool} has in XLM", kind, "xlm", "-", ["+balance:" + p], [p], "i128:10600000")
    says(f"what {pool} has in {coin}", kind, token, digest(coin), ["+data:" + p], [p], "i128:47500000")


def coins(me):
    """The other tokens: a payment, one by somebody else, one of too much, and one to something that is not an address."""
    for n in "coin-strict", "coin-checked", "bank":
        upload("coins", n)
        c, code = deploy("coins", n, "+data:me", "me", "i128:1000", "true"), digest(n)
        go = lambda what, key, to, amount, ok: send(f"{n}: {what}", key, "invoke", c, code, "transfer", "+data:" + me["coins"], "+data:" + to, "sign", me["coins"], to, f"i128:{amount}", codes=(0 if ok else -2,))
        go("a payment", "coins", me["other"], 30, True)
        go("a payment by a stranger", "small", me["small"], 30, False)
        go("a payment of too much", "coins", me["other"], 971, False)
        if n != "bank": go("a payment to a number", "coins", "7", 30, False)
        says(f"{n}: what is left", "coins", c, code, ["+data:me"], ["me"], "i128:970")
        says(f"{n}: what arrived", "coins", c, code, ["+data:" + me["other"]], [me["other"]], "i128:30")


def small(me):
    """hash-small, which bare does not sign for. The signatures are the same, so a copy of bare with its bytes in place of hash's does."""
    shutil.copytree("src", DIR + "/src")
    t, wasm = open(DIR + "/src/pq.c").read(), open("build/hash-small.wasm", "rb").read()
    raw = __import__("base64").b32decode(me["small"])[1:33]
    for pattern, new in (r"static const u8 HASH\[1025\] = \{.*?\n\};", f"static const u8 HASH[{len(wasm)}] = {{{','.join(map(str, wasm))}}};"), \
                        (r"static const holder MADE_THE_MAKERS = \{.*?\}\};", f"static const holder MADE_THE_MAKERS = {{false, {{{','.join(map(str, raw))}}}}};"), \
                        (r"HASH_WORK = \d+", "HASH_WORK = 36000000"):
        t, n = re.subn(pattern, new, t, flags=re.S)
        assert n == 1, pattern
    open(DIR + "/src/pq.c", "w").write(t)
    flags = re.search(r'^FLAGS="?([^"\n]*)', open("build.sh").read(), re.M)[1].split()
    subprocess.run(["clang", *flags, "-Wl,-dead_strip", "-o", DIR + "/bare-small", DIR + "/src/main.c"], check=True)
    upload("small", "maker")
    deploy("small", "maker", salt=digest("hash-small"))
    w = wallet("small", "hash", bare=DIR + "/bare-small")
    addresses["wallet hash-small"] = w
    send("an account pays hash-small", "small", "pay", w, 5000000)
    send("hash-small pays", "small", "pay", me["other"], 1000, "hash", bare=DIR + "/bare-small")
    send("a stranger tries to take from hash-small", "coins", "invoke", "xlm", "-", "transfer", "+balance:" + w, "+balance:me", "sign", w, "me", "i128:5", codes=(-2,))
    says("what hash-small has left", "small", "xlm", "-", ["+balance:" + w], [w], "i128:4999000")


def bare(me):
    """The examples in the other language, from source to running contract in one command."""
    for n in "counter", "token":
        src = f"lang/examples/{n}.cable"
        c = re.search(r"contract (C\w+)", send(f"launch {n}.cable", "bare", "launch", src, *([me["bare"]] if n == "token" else []), codes=(0, 0)))[1]
        addresses[n + ".cable"] = c
        call = lambda what, *a, key="bare", **k: send(f"{n}.cable: {what}", key, "call", c, src, *a, **k)
        if n == "counter":
            call("the first count", "increment", value="1"); call("the second, by another account", "increment", key="wire", value="2")
        else:
            call("mint", "mint", me["bare"], me["bare"], 1000)
            call("a stranger mints", "mint", me["wire"], me["wire"], 1000, key="wire", codes=(-2,))
            call("a payment", "transfer", me["bare"], me["other"], 30)
            call("a payment of too much", "transfer", me["bare"], me["other"], 971, codes=(-2,))
            call("what is left", "balance_of", me["bare"], value="i128:970"); call("what there is", "total", value="i128:1000")


def wire(me):
    """The compiler that is on the ledger makes the bytes that barec makes here."""
    for n in "pq", "hash", "maker", "setup", "examples/coin", "examples/vault", "examples/pool", "examples/batch":
        says(f"the compiler on testnet compiles {n}", "wire", COMPILER, digest("wire"), ["work=150"], [f"file:lang/wire/{n}.wire"], f"file:build/{os.path.basename(n)}.wasm", "compile")


def main():
    if os.path.exists(DIR): os.rename(DIR, f"{DIR}-{int(time.time())}")   # keys and records of an earlier run
    os.makedirs(DIR)
    me = {}
    for n in ACCOUNTS: me[n] = run("build/bare", "keygen", f"{DIR}/{n}").stdout.strip()
    def fund(address): urllib.request.urlopen(urllib.request.Request(f"https://friendbot.stellar.org/?addr={address}", headers={"User-Agent": "test"}), timeout=60).read()
    with concurrent.futures.ThreadPoolExecutor(4) as pool: list(pool.map(fund, me.values()))
    parts = [(trade, "pq", me, "coin", "pool", "vault", "batch"), (trade, "hash", me, "coin-installed", "pool-installed", "bank", "batch-signed"), (coins, me), (small, me), (bare, me), (wire, me)]
    def part(p):
        try: p[0](*p[1:])
        except Exception as e: bad(p[0].__name__, traceback.format_exc())
    with concurrent.futures.ThreadPoolExecutor(len(parts)) as pool: list(pool.map(part, parts))
    print(f"{len(todo)} transactions to prove. The archive takes up to six minutes", flush=True)
    with concurrent.futures.ThreadPoolExecutor(8) as pool: lines = list(pool.map(prove, todo))
    open(DIR + "/transactions.tsv", "w").write("\n".join(lines) + "\n")
    open(DIR + "/addresses", "w").write("".join(f"{k}\t{v}\n" for k, v in addresses.items()))
    print("\n".join(lines))
    print(f"{len(lines)} transactions proven" + (f", {len(wrong)} WRONG" if wrong else ": all passed"))
    return bool(wrong)


if __name__ == "__main__": sys.exit(main())
