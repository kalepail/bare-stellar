#!/usr/bin/env python3
"""The tweet-sized tokens, live on Stellar's testnet: decoded from the text of their tweets, uploaded, and used. About ten minutes.

Needs ./build.sh, and `npm install` in site/ for base2048. Every token gets four accounts of its own, which friendbot funds, and a pq
wallet that holds some of it. `bare result` proves from the archive what worked, what was refused and what every balance is. The
events come from Stellar's RPC server. Records are kept in build/tweet-testnet. Muxed destinations (p30) are not tried: bare has none.
testnet.py NAME... runs only those.
"""
import base64, concurrent.futures, hashlib, json, os, re, subprocess, sys, time, traceback, urllib.request

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import testnet as t                                                         # also goes to the top of the repository

t.DIR = "build/tweet-testnet"
SRC = "contracts/tweet-token"
TWEETS = {"core": ("fable-core.tweet.txt", "fable-core"), "full": ("fable-full.wp.tweet.txt", "fable-full.wp"), "compact": ("compact.txt", "compact"), "p30": ("p30.txt", "p30"), "p30-core": ("p30-core.tweet.txt", "p30-core")}   # the last one was posted
PLAIN = "core", "p30-core"                                                  # only Brotli, and without events
DECODE = "const {decode}=require('base2048');const fs=require('fs');let b=Buffer.from(decode(fs.readFileSync(0,'utf8').trimEnd().split('\\n').at(-1)));if(process.argv[1]=='brotli')b=require('zlib').brotliDecompressSync(b);process.stdout.write(b)"


def decoded(name):
    """From the tweet to a module, and whether that is the file it should be."""
    tweet, file = TWEETS[name]
    out = subprocess.run(["node", "-e", DECODE, "brotli" if name in PLAIN else "raw"], input=open(f"{SRC}/{tweet}", "rb").read(), cwd="site", capture_output=True, check=True).stdout
    path = f"{t.DIR}/{name}.wasm"
    open(path, "wb").write(out)
    if name not in PLAIN:
        os.rename(path, path + ".packed")
        subprocess.run([sys.executable, "-B", f"{SRC}/wirepack.py", "unpack", path + ".packed", path], check=True, capture_output=True)
    if open(path, "rb").read() != open(f"{SRC}/{file}.wasm", "rb").read(): raise RuntimeError(f"the tweet of {name} is not {file}.wasm")
    return path


def rpc(method, **params):
    r = urllib.request.Request("https://soroban-testnet.stellar.org", json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}).encode(), {"Content-Type": "application/json", "User-Agent": "test"})
    return json.load(urllib.request.urlopen(r, timeout=30))["result"]
def token(name):
    path = decoded(name)
    code = hashlib.sha256(open(path, "rb").read()).hexdigest()
    who = {r: t.run("build/bare", "address", f"{t.DIR}/{name}-{r}").stdout.strip() for r in ("admin", "holder", "spender", "thief")}
    admin, holder, spender, thief = who.values()
    size = os.path.getsize(path)
    t.send(f"{name}: upload the {size} bytes", f"{name}-admin", "upload", path)
    salt = "5a" * 32
    c = re.search(r"contract (C\w+)", t.send(f"{name}: create", f"{name}-admin", "deploy", code, salt, *(["me"] if name[:3] == "p30" else [])))[1]
    t.addresses[f"{name}, {size} bytes"] = c
    t.send(f"{name}: pay for 180 days", f"{name}-admin", "renew", 180, c, code, codes=(0, 0))   # some calls extend to the most there is, which costs more than bare offers for a call
    ok, no = (0,), (-2,)
    def call(what, by, f, *a, codes=ok, sign=True, value=None, how="sign"):
        return t.send(f"{name}: {what}", f"{name}-{by}", "invoke", c, code, f, "write", "+balance:me", *([how] if sign else []), *a, codes=codes, value=value)
    def says(what, f, *a, value=None): call(what, "admin", f, *a, sign=False, value=value)
    if name == "compact":
        call("a stranger tries to become its admin", "thief", "i", thief, "hex:" + salt, codes=no)
        call("its admin is set", "admin", "i", admin, "hex:" + salt)
    elif name[:3] != "p30":
        first = "_" if name == "full" else ""                                # what the function is called in that tweet
        call("its admin is set", "admin", first, admin)
        call("a stranger tries to become its admin", "thief", first, thief, codes=no)
    call("mint", "admin", "mint", admin, "i128:1000")
    call("a stranger mints", "thief", "mint", thief, "i128:1000", codes=no)
    says("name", "name"); says("symbol", "symbol"); says("decimals", "decimals", value="0")
    call("transfer", "admin", "transfer", admin, holder, "i128:300")
    call("transfer of too much", "holder", "transfer", holder, admin, "i128:301", codes=no)
    call("a stranger transfers", "thief", "transfer", holder, thief, "i128:1", codes=no)
    call("transfer to a number", "holder", "transfer", holder, "7", "i128:1", codes=no)
    far = int(t.todo[-1][1].split()[0]) + 100000
    call("approve", "holder", "approve", holder, spender, "i128:100", str(far))
    call("transfer_from", "spender", "transfer_from", spender, holder, spender, "i128:40")
    call("transfer_from more than is left", "spender", "transfer_from", spender, holder, spender, "i128:61", codes=no)
    call("a stranger's transfer_from", "thief", "transfer_from", thief, holder, thief, "i128:1", codes=no)
    call("burn_from", "spender", "burn_from", spender, holder, "i128:10")
    says("what is left of the allowance", "allowance", holder, spender, value="i128:50")
    call("burn", "holder", "burn", holder, "i128:5")
    call("burn of too much", "holder", "burn", holder, "i128:246", codes=no)
    w = re.search(r"wallet (C\w+)", t.send(f"{name}: create a pq wallet", f"{name}-admin", "wallet", "pq", codes=(0, 0)))[1]
    call("transfer to the pq wallet", "admin", "transfer", admin, w, "i128:50")
    call("a stranger transfers from the pq wallet", "thief", "transfer", w, thief, "i128:1", codes=no)
    call("the pq wallet transfers", "admin", "transfer", w, holder, "i128:20", how="sign:pq")
    now = rpc("getLatestLedger")["sequence"]
    call("approve until a ledger that is over", "holder", "approve", holder, thief, "i128:9", str(now - 5), codes=no)
    end = rpc("getLatestLedger")["sequence"] + 12
    call("approve for a minute", "holder", "approve", holder, thief, "i128:9", str(end))
    call("transfer_from within that minute", "thief", "transfer_from", thief, holder, thief, "i128:2")
    while rpc("getLatestLedger")["sequence"] <= end + 1: time.sleep(3)
    call("transfer_from after it", "thief", "transfer_from", thief, holder, thief, "i128:2", codes=no)
    says("the allowance after it", "allowance", holder, thief, value="i128:0")
    for x, a, n in ("the admin", admin, 650), ("the holder", holder, 263), ("the spender", spender, 40), ("the pq wallet", w, 30), ("the stranger", thief, 2): says(f"what {x} has", "balance", a, value=f"i128:{n}")
    first = min(int(j[1].split()[0]) for j in list(t.todo) if j[0].startswith(name + ":"))
    time.sleep(10)                                                          # for the RPC server to have the last one
    seen = [e for e in rpc("getEvents", startLedger=first, filters=[{"type": "contract", "contractIds": [c]}], pagination={"limit": 200})["events"]]
    got = [base64.b64decode(e["topic"][0])[8:].rstrip(b"\0").decode() for e in seen]
    want = ["mint", "transfer", "approve", "transfer", "burn", "burn", "transfer", "transfer", "approve", "transfer"] if name not in PLAIN else []
    print(f"events of {name}: {' '.join(got) or 'none'}", flush=True)
    if got != want: t.bad(f"the events of {name}", got)


def main():
    names = sys.argv[1:] or list(TWEETS)
    if os.path.exists(t.DIR): os.rename(t.DIR, f"{t.DIR}-{int(time.time())}")
    os.makedirs(t.DIR)
    keys = [t.run("build/bare", "keygen", f"{t.DIR}/{n}-{r}").stdout.strip() for n in names for r in ("admin", "holder", "spender", "thief")]
    def fund(a): urllib.request.urlopen(urllib.request.Request(f"https://friendbot.stellar.org/?addr={a}", headers={"User-Agent": "test"}), timeout=60).read()
    def part(n):
        try: token(n)
        except Exception: t.bad(n, traceback.format_exc())
    with concurrent.futures.ThreadPoolExecutor(4) as pool: list(pool.map(fund, keys)); list(pool.map(part, names))
    print(f"{len(t.todo)} transactions to prove. The archive takes up to six minutes", flush=True)
    with concurrent.futures.ThreadPoolExecutor(8) as pool: lines = list(pool.map(t.prove, t.todo))
    open(t.DIR + "/transactions.tsv", "w").write("\n".join(lines) + "\n")
    open(t.DIR + "/addresses", "w").write("".join(f"{k}\t{v}\n" for k, v in t.addresses.items()))
    print("\n".join(lines))
    print(f"{len(lines)} transactions proven" + (f", {len(t.wrong)} WRONG" if t.wrong else ": all passed"))
    return bool(t.wrong)


if __name__ == "__main__": sys.exit(main())
