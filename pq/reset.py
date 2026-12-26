#!/usr/bin/env python3
"""Everything after Stellar has cleared its test network. If it has not, this pays for what all wallets share for another 180 days, the most there is.

pq/reset.py KEYFILE [deploy]    After a reset, KEYFILE is a new account (build/pq keygen), which becomes MADE_THE_MAKER in pq/pq.c; otherwise any account. With deploy, the wallet's page goes live at the end.
Needs what pq/testnet.py and wallet/build.sh need. About ten minutes after a reset, and a few seconds otherwise. spec/19 says what it does and why.
"""
import base64, datetime, os, re, subprocess, sys, time, urllib.request

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
if len(sys.argv) not in (2, 3) or sys.argv[2:] not in ([], ["deploy"]): sys.exit(__doc__)
KEY, STORE = sys.argv[1], "https://aws-public-blockchain.s3.us-east-2.amazonaws.com/"
LIST = "https://raw.githubusercontent.com/stellar/go-stellar-sdk/main/ingest/ledgerbackend/configs/captive-core-testnet.cfg"
def get(url): return urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "test"}), timeout=60).read().decode()
def run(*a): print("$", *a, flush=True); subprocess.run(a, check=True)
def said(*a): return subprocess.run(a, capture_output=True, text=True, check=True).stdout
def change(file, pattern, new):
    text, n = re.subn(pattern, new, open(file).read())
    assert n == 1, f"{file} does not have {pattern} once"
    open(file, "w").write(text)
def set_maker(account, committed, file="pq/pq.c"):
    pub = base64.b32decode(account)[1:33]
    key = lambda s: bytes(int(x) for x in re.search(r"MADE_THE_MAKER = \{false, \{[^\n]*\n\s*([\d, ]+)\}\};", s)[1].split(","))
    if pub == key(committed): sys.exit("KEYFILE is the old maker's account. Run build/pq keygen first so old permissions can't work again.")
    change(file, r"(MADE_THE_MAKER = \{false, \{ // the account that created it, )G[A-Z2-7]{55}(\. It has no power over it\n\s*)[\d, ]+(?=\}\};)", rf"\g<1>{account}\g<2>{', '.join(map(str, pub))}")

FOLDER = r"(?<=ledgers/testnet/)20\d\d-\d\d-\d\d(?=/)"
newest, ours = max(re.findall(FOLDER, get(STORE + "?list-type=2&prefix=v1.1/stellar/ledgers/testnet/&delimiter=/"))), re.search(FOLDER, open("wallet/worker.js").read())[0]   # the page's is changed last, so if anything goes wrong before, run this again
run("./build.sh")
account = re.search(r"G[A-Z2-7]{55}", said("build/pq", "address", KEY))[0]
if newest == ours: print(f"Testnet has not been cleared since {ours}.")
else:
    print(f"Testnet was cleared: the store begins again on {newest}, and not on {ours}.")
    # The validators' keys are the one thing here that everything else rests on. So they only change by hand.
    listed = dict(re.findall(r'PUBLIC_KEY="(\w+)"\s+ADDRESS="([\w.-]+)"', get(LIST)))
    here = {host: bytes(int(x, 16) for x in re.findall(r"0x(\w\w)", key)) for host, key in re.findall(r'\{"(core-testnet\d\.stellar\.org)", \{(.*?)\}\}', open("src/consensus.c").read(), re.S)}
    if {host: base64.b32decode(k)[1:33] for k, host in listed.items()} != here: sys.exit(f"The validators are not those in src/consensus.c any more. Compare them with {LIST}")
    set_maker(account, said("git", "show", "HEAD:pq/pq.c"))
    change("src/consensus.c", FOLDER, newest)
    run("./build.sh")
    for _ in range(6):
        try: get(f"https://friendbot.stellar.org/?addr={account}"); break
        except OSError as e:
            if getattr(e, "code", 0) == 400: break                                                         # an earlier run asked already
            time.sleep(5)
    else: sys.exit("friendbot does not answer")
    text = subprocess.run(["build/pq", "maker", KEY], capture_output=True, text=True).stdout; print(text)   # fails if an earlier run made it. The test looks at it
    FIRST = r"(?<=const FIRST = )\d+"; before = re.search(FIRST, open("wallet/worker.js").read())[0]
    change("wallet/worker.js", FIRST, str(min(int(before), int(re.search(r"included in ledger (\d+)", text)[1]))))   # if an earlier run made it, that one's is lower
    run(sys.executable, "pq/testnet.py")                                                                   # which also uploads the token's code
    run("wallet/build.sh"); run("node", "tests/page.mjs")
text = said("build/pq", "maker", KEY, "180"); print(text)
until, day = int(re.findall(r"included in ledger (\d+)", text)[-1]) + 180 * 17280, datetime.date.today() + datetime.timedelta(180)
change("spec/19-after-a-testnet-reset.md", r"until ledger [\d,]+, about \d+ \w+ \d{4}", f"until ledger {until:,}, about {day:%-d %B %Y}")
change("README.md", r"(?<=and is paid for until )\w+ \d{4}", f"{day:%B %Y}")
if newest != ours: change("wallet/worker.js", FOLDER, newest)
print(f"What all wallets share is paid for until ledger {until:,}, about {day:%-d %B %Y}.")
if newest != ours or sys.argv[2:]:
    if sys.argv[2:]: subprocess.run(["wrangler", "deploy"], cwd="wallet", check=True)
    else: print("Left to do: (cd wallet && wrangler deploy)")
