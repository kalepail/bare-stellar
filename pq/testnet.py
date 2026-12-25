#!/usr/bin/env python3
"""The pq wallet for real, on Stellar's testnet, sent by build/pq. Some four minutes, most of it waiting until what was signed for payments that fail has expired.

Three new keys, a and b with a wallet each and c for a's wallet as well. Friendbot gives them money. Each command says what came of it, and `result` has to say the same afterwards. What everybody has at the end
is asked of Stellar's own servers, which this project does not otherwise trust or need, and has to be what `moved` can prove.
testnet.py KEYFILE creates the maker first, which is needed once for each version of the code and takes the key of the account in pq.c.
"""
import base64, concurrent.futures, hashlib, json, os, re, shutil, subprocess, sys, time, urllib.request

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIR, X, PQ = "build/pq-testnet", 10_000_000, "build/pq"
if os.path.exists(DIR): os.rename(DIR, f"{DIR}-{int(time.time())}")
os.makedirs(DIR, mode=0o700)
todo, wrong = [], []

def http(url, body=None):
    r = urllib.request.Request(url, json.dumps(body).encode() if body else None, {"User-Agent": "test", "Content-Type": "application/json"})
    return json.loads(urllib.request.urlopen(r, timeout=60).read())
def check(what, good, more=""):
    print("ok   " if good else "WRONG", what, "" if good else more, flush=True)
    if not good: wrong.append(what)
def pq(what, *a, sends=1, works=True, exit=None, little=0):
    """works: what it should say came of it. exit: what the command should end with, if not that. little: how often it should find that it had declared too little,
    if it is sent by a program that starts with half of what a payment needs."""
    if exit is None: exit = 0 if works else 1
    r = subprocess.run([LOW if little else PQ, *map(str, a)], capture_output=True, text=True)
    text = r.stdout + r.stderr
    open(f"{DIR}/log", "a").write(f"## {what}\n{text}\n")
    proofs = re.findall(r"result (\d+ \w{64} \w{64})", text)
    says = len(re.findall(rf"^{'succeeded' if works else 'failed'}, fee \d+ stroops$", text, re.M))
    check(what, r.returncode == exit and len(proofs) == says + little == sends + little and text.count("Trying again with twice as much") == little, f"exit {r.returncode}\n{text}")
    todo.extend((what, p, works and i >= little) for i, p in enumerate(proofs))
    return text
def prove(job):
    what, proof, works = job
    r = subprocess.run([PQ, "result", *proof.split()], capture_output=True, text=True)
    fee = re.search(r"fee (\d+)", r.stdout)
    return what, proof.split(), r.stdout.startswith("succeeded") if r.stdout else None, works, int(fee[1]) if fee else 0

def raw(strkey): return base64.b32decode(strkey)[1:33]
def n4(n): return n.to_bytes(4, "big")
def entry(contract, key):
    """A contract's lasting entry as it is in the ledger, or nothing, as Stellar's servers say."""
    got = http("https://soroban-testnet.stellar.org", {"jsonrpc": "2.0", "id": 1, "method": "getLedgerEntries", "params": {"keys": [base64.b64encode(n4(6) + n4(1) + contract + key + n4(1)).decode()]}})["result"]["entries"]
    return base64.b64decode(got[0]["xdr"]) if got else b""
def has(who):
    """Stroops, as Stellar's servers say."""
    if who[0] == "G": return next(round(float(b["balance"]) * X) for b in http(f"https://horizon-testnet.stellar.org/accounts/{who}")["balances"] if b["asset_type"] == "native")
    xlm = hashlib.sha256(n4(8) + hashlib.sha256(b"Test SDF Network ; September 2015").digest() + n4(1) + n4(0)).digest()
    data = entry(xlm, n4(16) + n4(1) + n4(2) + n4(15) + n4(7) + b"Balance\0" + n4(18) + n4(1) + raw(who))
    return int.from_bytes(data[(at := data.index(b"amount\0\0") + 12):at + 16], "big")

LOW = f"{DIR}/low"
open(LOW + ".c", "w").write(re.sub(r"ASK_WORK = \d+", "ASK_WORK = 1700000", open("pq/pq.c").read()).replace("../src/core.c", "../../src/core.c"))
subprocess.run("clang -std=c11 -Oz -ffreestanding -nostdinc -fno-stack-protector -Wno-unused-function -Wl,-dead_strip -o".split() + [LOW, LOW + ".c"], check=True)
if len(sys.argv) > 1: pq("the maker", "maker", sys.argv[1], sends=3); pq("the maker for 180 days", "maker", sys.argv[1], 180, sends=2)
maker = subprocess.run(["wat2wasm", "pq/maker.wat", "--output=-"], capture_output=True, check=True).stdout
root = bytes(map(int, re.search(r"MADE_THE_MAKER = \{false, \{.*?\n(.*?)\}\}", open("pq/pq.c").read(), re.S)[1].split(",")))
at = hashlib.sha256(n4(8) + hashlib.sha256(b"Test SDF Network ; September 2015").digest() + n4(0) * 3 + root + (code := hashlib.sha256(maker).digest())).digest()
check("the maker is ordinary wasm with the code that is here, so nobody can change it", n4(19) + n4(0) + code + n4(0) in entry(at, n4(20)))
A, B, C, account, wallet, name = f"{DIR}/a", f"{DIR}/b", f"{DIR}/c", {}, {}, {}
for k in A, B, C:
    t = pq(f"key {k[-1]}", "keygen", k, *([wallet[A]] if k == C else []), sends=0)
    account[k], name[k], wallet[k] = [re.search(rf"\b{x}[A-Z2-7]{{55}}\b", t)[0] for x in "GXC"]
check("c is for a's wallet", wallet[C] == wallet[A])
with concurrent.futures.ThreadPoolExecutor(8) as pool:
    def at_once(*jobs): return [f.result() for f in [pool.submit(*j[:-1], **j[-1]) for j in jobs]]
    at_once(*[(http, f"https://friendbot.stellar.org/?addr={account[k]}", {}) for k in (A, B, C)])
    pq("money for a, before the wallet exists", "fund", A, 100 * X)
    pq("a pays without a wallet", "pay", A, account[B], X, works=False)
    pq("b creates a's wallet", "wallet", B, A)
    at_once((pq, "a's wallet a second time", "wallet", A, dict(works=False)), (pq, "c pays, which does not count yet", "pay", C, account[B], X, dict(works=False)))
    pq("a pays an account", "pay", A, account[B], 2 * X)
    pq("the same again at once", "pay", A, account[B], 2 * X, exit=1)
    todo.pop()                                                                  # the same transaction as before
    pq("a pays a contract that does not exist yet", "pay", A, wallet[B], 3 * X)
    pq("the same contract, which has something now", "pay", A, wallet[B], 4 * X)
    pq("a pays, b sends it and pays the fee", "pay", B, account[B], 5 * X, A)
    pq("more than there is", "pay", A, account[B], 1000 * X, works=False)
    # The same payment from two senders at the same moment. Both may be told that it is not sure. It must arrive once.
    before = has(wallet[A])
    twice = [subprocess.Popen([PQ, "pay", *a], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) for a in ((A, wallet[B], str(6 * X)), (B, wallet[B], str(6 * X), A))]
    said = [p.communicate()[0] for p in twice]
    open(f"{DIR}/log", "a").write("## two senders at once\n" + "\n---\n".join(said) + "\n")
    check("two senders at once: it is paid once", before - has(wallet[A]) == 6 * X, f"{before - has(wallet[A])}\n" + "\n".join(said))
    at_once((pq, "a's wallet for 30 days more", "renew", C, 30, dict(sends=2)), (pq, "b's wallet", "wallet", B, {}),
            (pq, "a pays, and had declared too little at first", "pay", A, account[B], 10 * X, dict(little=1)))
    pq("b pays from what it was sent before it existed", "pay", B, account[A], 13 * X)
    pq("a names c as well", "allow", A, name[C])
    check("and right after it another list, which is not sent", "only one of these counts at a time" in pq("another list", "allow", A, exit=1))
    todo.pop()                                                                  # what came of the first one
    at_once((pq, "c pays", "pay", C, account[B], 7 * X, {}), (pq, "a still pays", "pay", A, account[B], 8 * X, {}))
    pq("c takes a off", "allow", C)
    at_once((pq, "a pays, which does not count any more", "pay", A, account[B], X, dict(works=False)), (pq, "c still pays", "pay", C, account[B], 9 * X, {}))
    pq("a names itself again", "allow", A, works=False)
    check("a's wallet has what is left", has(wallet[A]) == (100 - 2 - 3 - 4 - 5 - 6 - 7 - 8 - 9 - 10) * X, str(has(wallet[A])))
    check("b's wallet has nothing left", has(wallet[B]) == 0, str(has(wallet[B])))
    rows = list(pool.map(prove, todo))
ledgers = [int(r[1][0]) for r in rows]
for k in A, B:                                                                  # the wallets are new, so all they have must have come in these ledgers
    r = subprocess.run([PQ, "moved", wallet[k], str(min(ledgers)), str(max(ledgers))], capture_output=True, text=True)
    lines = re.findall(r"^(received|sent) (\d+) stroops (?:from|to) [GC][A-Z2-7]{55} in transaction \w{64}$", r.stdout, re.M)
    left = sum(int(n) if way == "received" else -int(n) for way, n in lines)
    whole = r.stdout.count("that is all of ledger") == max(ledgers) - min(ledgers) + 1
    check(f"proven: all {len(lines)} transfers of {k[-1]}'s wallet add up", not r.returncode and whole and left == has(wallet[k]), f"{left}\n{r.stdout[-300:]}{r.stderr}")
for what, (ledger, _, tx), did, works, fee in rows:
    check(f"proven: {what}: {'worked' if did else 'refused' if did is False else 'NOT KNOWN'}, {fee:,} stroops, ledger {ledger}", did == works)
fees = sum(r[4] for r in rows)
open(f"{DIR}/transactions.tsv", "w").write("".join(f"{w}\t{'worked' if d else 'refused'}\t{f}\t{p[0]}\t{p[2]}\n" for w, p, d, _, f in rows))
open(f"{DIR}/addresses", "w").write("".join(f"{k[-1]}\t{account[k]}\t{wallet[k]}\n" for k in (A, B)))
print(f"{len(rows)} transactions proven: " + (f"WRONG: {wrong}" if wrong else "all passed"))
sys.exit(bool(wrong))
