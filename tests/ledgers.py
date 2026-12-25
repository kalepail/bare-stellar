#!/usr/bin/env python3
"""src/zstd.c, src/store.c and wallet/worker.js on real files: the newest ledgers of testnet and mainnet, and files that are packed here in many ways.
Every one has to unpack to what the real zstd says, every ledger has to match its own hashes, and damaged copies must do no harm.
Needs zstd, and node for the last part. Under a minute. Only reads.
"""
import base64, concurrent.futures as cf, glob, gzip, json, os, random, re, shutil, subprocess, sys, urllib.request

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIR, STORE, r = "build/ledgers", "https://aws-public-blockchain.s3.us-east-2.amazonaws.com/", random.Random(7)
FLAGS = "-std=c11 -O2 -ffreestanding -nostdinc -fno-stack-protector -Wall -Wextra -Werror -Wno-unused-function -Wl,-dead_strip".split()
shutil.rmtree(DIR, ignore_errors=True); os.makedirs(DIR)
get = lambda path: urllib.request.urlopen(STORE + path, timeout=30).read()
run = lambda *a: subprocess.run(a, capture_output=True, text=True)
pool = cf.ThreadPoolExecutor(8)

def newest(net, count):
    names = re.findall(r"<Key>([^<]*\.xdr\.zst)</Key>", get(f"?list-type=2&max-keys={count + 1}&prefix=v1.1/stellar/ledgers/{net}/").decode())
    def one(p): open(f"{DIR}/{net[0]}{p.split('--')[-1]}", "wb").write(get(p))
    if len(names) < count: sys.exit(f"the store lists only {len(names)} ledgers of {net}")
    return len(list(pool.map(one, names)))
def data(kind, n):
    if kind == "zeros": return bytes(n)
    if kind == "random": return r.randbytes(n)
    if kind == "few": return bytes(r.choices(b"\0\1\2\3\xff", weights=[60, 20, 10, 5, 1], k=n))
    if kind == "skew": return bytes(min(255, int(r.expovariate(.05))) for _ in range(n))
    if kind == "far": return (a := r.randbytes(5000)) + r.randbytes(n) + a
    words, o = [bytes(r.choices(b"abcdefghijklmnopqrstuvwxyz", k=r.randint(1, 9))) for _ in range(400)], bytearray()
    while len(o) < n: o += r.choice(words) + b" " if kind == "text" else data(r.choice(["zeros", "random", "text", "few", "skew"]), r.randint(1, 60000))
    return bytes(o[:n])
WAYS = [["-1"], ["-3"], ["-9"], ["-19"], ["--ultra", "-22"], ["--fast=5"], ["-5", "--no-check"], ["-12", "--long=24"], ["-3", "-B4096"]]
def pack():
    made = 0
    for kind in "zeros", "random", "text", "few", "skew", "far", "mixed":
        for n in 0, 1, 2, 7, 100, 255, 256, 1023, 1024, 5000, 16384, 70000, 131071, 131072, 131073, 300000:
            b = data(kind, n)
            for way in r.sample(WAYS, 2):
                made += 1
                subprocess.run(["zstd", "-q", "-f", *way, "-o", f"{DIR}/{kind}{n}.{made}.zst"], input=b, check=True)
    return made

if not shutil.which("zstd"): sys.exit("zstd is needed, to compare with")
folder = re.search(r"ledgers/(testnet/[0-9-]+)/", open("src/consensus.c").read())[1] # it has a new one after each reset
real = newest(folder, 60) + newest("pubnet", 25); made = pack()
subprocess.run(["clang", "-std=c11", "-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-o", f"{DIR}/zstdtest", "tests/zstdtest.c"], check=True)
subprocess.run(["clang", *FLAGS, "-o", f"{DIR}/ledgertest", "tests/ledgertest.c"], check=True)
files = sorted(glob.glob(f"{DIR}/*.zst")); bad = 0
def report(ok, what): global bad; bad += not ok; print("ok    " if ok else "FAIL  ", what, sep="")

u = run(f"{DIR}/zstdtest", *files)
same = sum(pool.map(lambda f: os.path.exists(f + ".out") and subprocess.run(["zstd", "-dcq", "--long=31", f], capture_output=True).stdout == open(f + ".out", "rb").read(), files))
report(not u.returncode and same == len(files), f"{same} of {len(files)} files unpack to what zstd says ({real} ledgers, {made} packed here){u.stderr[-500:]}")
l = run(f"{DIR}/ledgertest", *(f + ".out" for f in files if re.search(r"/[tp]\d+\.xdr", f)))
report(not l.returncode, l.stdout.strip())
damaged = list(pool.map(lambda i: run(f"{DIR}/zstdtest", "-100", *files[i::8]), range(8)))
report(not any(d.returncode for d in damaged), f"{100 * len(files)} damaged copies did no harm{''.join(d.stderr[-500:] for d in damaged)}")

# What worker.js finds, in the ledgers and in the files of testnet's state now, against a plain search. JUDGE runs its own functions.
JS = open("wallet/worker.js").read(); KEY = bytes.fromhex(re.search(r"XLM_OF = hex\('(\w+)'", JS)[1] + re.search(r"WORD = '(\w+)'", JS)[1] + "0000001200000001")
JUDGE = """import { readFileSync } from 'node:fs'; import { createHash } from 'node:crypto';
const [dir, ...jobs] = process.argv.slice(1), all = {}, js = readFileSync('wallet/worker.js', 'utf8').replace(/import .* 'cloudflare:sockets';/, '') + 'export { names, search };';
let damage = null;
globalThis.fetch = async url => { const b = readFileSync(dir + '/' + url.split('/').pop()); if (damage !== null) b[Math.floor(damage * b.length)] ^= 1; return new Response(b); };
crypto.DigestStream = class extends WritableStream { constructor() { const h = createHash('sha256'); let done; super({ write(b) { h.update(b); }, close() { done(h.digest()); } }); this.digest = new Promise(r => { done = r; }); } };
const { names, search } = await import('data:text/javascript,' + encodeURIComponent(js));
for (const j of jobs) {
  const [file, key] = j.split(':'), keys = [Buffer.from(key ?? '', 'hex')];
  if (!key) { all[file] = await names(file); continue; }
  keys.unshift(Buffer.concat([keys[0], Buffer.alloc(1, 7)])); // one that is nowhere, as the Worker asks for two at a time
  all[j] = await search(file, keys);
  for (damage of [.2, .4, .6, .8]) await search(file, keys).then(f => { if (JSON.stringify(f) !== JSON.stringify(all[j])) all[j] = 'took a damaged file'; }, () => {});
  damage = null;
}
console.log(JSON.stringify(all));"""
def touched(b):
    found, at = [], -1
    while (at := b.find(KEY, at + 1)) >= 0: found.append(base64.b32encode(b"\x10" + b[at + len(KEY):at + len(KEY) + 4]).decode())
    return list(dict.fromkeys(found))
def rows(b): # length | 0 or 2: has this value, 1: is in the other list now | ledger, if it has a value | 6: a contract's data | ...
    at = 0
    while at < len(b): n = int.from_bytes(b[at:at + 4], "big") & 0x7fffffff; yield b[at + 4:at + 4 + n]; at += 4 + n
def state(b, key):
    oldest, found = 0xffffffff, {}
    for x in rows(b):
        if x[3] in (0, 2) and x[0] == 0:
            oldest = min(oldest, int.from_bytes(x[4:8], "big"))
            if x[8:12] == b"\0\0\0\6" and x[16:].startswith(key): found = {"changed": int.from_bytes(x[4:8], "big"), "value": x[16 + len(key):][:48].hex()}
    return {**found, "oldest": oldest}
ARCHIVE = re.search(r"ARCHIVE = '(.*?)'", JS)[1]
archived = lambda path: urllib.request.urlopen(urllib.request.Request(ARCHIVE + path, headers={"User-Agent": "test"}), timeout=30).read() # it refuses Python's own name
def one(h):
    b = archived(f"bucket/{h[:2]}/{h[2:4]}/{h[4:6]}/bucket-{h}.xdr.gz"); open(f"{DIR}/bucket-{h}.xdr.gz", "wb").write(b); b = gzip.decompress(b)
    has = sorted({x[i:i + len(KEY) + 36] for x in rows(b) for i in (8, 16) if x[i:].startswith(KEY)})                              # XLM of contracts
    whole = sorted({x[16:60] for x in rows(b) if x[3] in (0, 2) and x[8:12] == b"\0\0\0\6" and x[52:60] == b"\0\0\0\x14\0\0\0\1"})     # contracts themselves
    return {f"{h}:{k.hex()}": state(b, k) for k in r.sample(has, min(3, len(has))) + r.sample(whole, min(2, len(whole))) + [KEY + bytes(35) + b"\1"]}
want = {os.path.basename(f): touched(open(f + ".out", "rb").read()) for f in files if re.search(r"/[tp]\d+\.xdr", f)}
found = {k: v for part in pool.map(one, [h for l in json.loads(archived(".well-known/stellar-history.json"))["currentBuckets"][:5] for h in (l["curr"], l["snap"]) if h.strip("0")]) for k, v in part.items()}
def judge(jobs): j = run("node", "--input-type=module", "-e", JUDGE, DIR, *jobs); return json.loads(j.stdout or "{}"), j.stderr[-500:]
for what, w in ("wallets each ledger touched", want), ("balances and contracts in the state", found):
    said, problem = judge(w); right = sum(said.get(k) == v for k, v in w.items())
    report(right == len(w) > 0, f"the Worker finds the {what}: {right} of {len(w)}{problem}")
print("FAILED" if bad else "all passed")
sys.exit(bad != 0)
