#!/usr/bin/env python3
"""The current per-entry token for real, on Stellar's testnet. About three minutes.

Needs token/build.sh. Four new accounts, which friendbot gives money. The client proves what came of each call.
What everybody has at the end is asked of Stellar's own servers, which this project does not otherwise trust or need.
"""
import base64, concurrent.futures, json, os, re, subprocess, sys, time, urllib.request

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIR, TOKEN = "build/token-testnet", "build/token"
if os.path.exists(DIR): os.rename(DIR, f"{DIR}-{int(time.time())}")
os.makedirs(DIR, mode=0o700)
rows, wrong = [], []

def http(url, body=None):
    r = urllib.request.Request(url, json.dumps(body).encode() if body else None, {"User-Agent": "test", "Content-Type": "application/json"})
    return json.loads(urllib.request.urlopen(r, timeout=60).read())
def friendbot(who):
    """Money for a new account. Sometimes it has too much to do. If it gave some and could not say so, it says 400 the next time."""
    for _ in range(6):
        try: return http(f"https://friendbot.stellar.org/?addr={who}")
        except OSError as e:
            if getattr(e, "code", 0) == 400: return
            time.sleep(5)
    sys.exit("friendbot does not answer")
def rpc(method, params=None): return http("https://soroban-testnet.stellar.org", {"jsonrpc": "2.0", "id": 1, "method": method} | ({"params": params} if params else {}))["result"]
def check(what, good, more=""):
    print("ok   " if good else "WRONG", what, "" if good else more, flush=True)
    if not good: wrong.append(what)
def token(what, *a, works=True, sends=1):
    r = subprocess.run([TOKEN, *map(str, a)], capture_output=True, text=True)
    text = r.stdout + r.stderr
    open(f"{DIR}/log", "a").write(f"## {what}\n{text}\n")
    said = re.findall(r"result (\d+) \w{64} (\w{64})\n(succeeded|failed), fee (\d+)", text)
    check(what, r.returncode == (not works) and len(said) == sends and all(s[2] == ("succeeded" if works else "failed") for s in said), text)
    rows.extend((what, "worked" if s[2] == "succeeded" else "refused", s[3], s[0], s[1]) for s in said)
    return text
def raw(strkey): return base64.b32decode(strkey)[1:33]
def n4(n): return n.to_bytes(4, "big")

WASM = f"{DIR}/token.wasm"
subprocess.run(["wat2wasm", "token/token.wat", "-o", WASM], check=True)
key = {r: f"{DIR}/{r}" for r in ("admin", "holder", "spender", "thief")}
who = {r: subprocess.run([TOKEN, "keygen", k], capture_output=True, text=True, check=True).stdout.strip() for r, k in key.items()}
with concurrent.futures.ThreadPoolExecutor(4) as pool: list(pool.map(friendbot, who.values()))
text = token("the code, and the token with its admin", "create", key["admin"], WASM, sends=2)
C = re.search(r"token (C\w{55})", text)[1]
open(f"{DIR}/address", "w").write(C + "\n")
def call(what, f, by, *a, works=True): token(what, f, key[by], C, WASM, *a, works=works)
admin, holder, spender, thief = who.values()
call("mint", "mint", "admin", admin, 1000)
call("a stranger mints", "mint", "thief", thief, 1000, works=False)
call("transfer", "transfer", "admin", admin, holder, 300)
call("transfer to a muxed account", "transfer", "admin", admin, holder + ":7", 20)
call("transfer to a muxed contract", "transfer", "admin", admin, C + ":18446744073709551615", 9)
call("transfer to a contract", "transfer", "admin", admin, C, 1)
call("transfer of too much", "transfer", "holder", holder, admin, 321, works=False)
call("a stranger transfers", "transfer", "thief", holder, thief, 1, works=False)
call("mint to a muxed account, which only transfer takes", "mint", "admin", holder + ":7", 1, works=False)
end = rpc("getLatestLedger")["sequence"] + 14
call("approve for a minute", "approve", "holder", holder, spender, 100, end)
call("transfer_from", "transfer_from", "spender", spender, holder, spender, 40)
call("a stranger's transfer_from", "transfer_from", "thief", thief, holder, thief, 1, works=False)
call("transfer_from more than is left", "transfer_from", "spender", spender, holder, spender, 61, works=False)
call("burn_from", "burn_from", "spender", spender, holder, 10)
call("burn", "burn", "holder", holder, 5)
while rpc("getLatestLedger")["sequence"] <= end + 1: time.sleep(2)
call("transfer_from after that minute", "transfer_from", "spender", spender, holder, spender, 1, works=False)
call("approve until a ledger that is over", "approve", "holder", holder, spender, 9, end, works=False)

def address(a): return n4(18) + (n4(1) if a[0] == "C" else n4(0) * 2) + raw(a)
def has(a):
    k = n4(6) + n4(1) + raw(C) + address(a) + n4(1)                  # a persistent balance's LedgerKey
    entries = rpc("getLedgerEntries", {"keys": [base64.b64encode(k).decode()]})["entries"]
    if not entries: return 0
    data = base64.b64decode(entries[0]["xdr"])
    marker = address(a) + n4(1) + n4(10)                            # key, durability, then an i128 value
    at = data.index(marker) + len(marker)
    return int.from_bytes(data[at:at + 16], "big")
want = {"admin": (admin, 670), "holder": (holder, 265), "spender": (spender, 40), "the token itself": (C, 10), "thief": (thief, 0)}
for r, (a, n) in want.items(): check(f"what {r} has: {n}", has(a) == n, str(has(a)))
open(f"{DIR}/transactions.tsv", "w").write("".join("\t".join(r) + "\n" for r in rows))
print(f"{C}: {len(rows)} transactions proven, " + (f"WRONG: {wrong}" if wrong else "all passed"))
sys.exit(bool(wrong))
