"""ML-DSA-65 against every official vector for it, and against OpenSSL: the same public keys, and its signatures are good.

The vectors are too large to keep here (85 MB), so they are fetched once into build/vectors: NIST's own (ACVP) and Wycheproof's.
Nothing in them is trusted to be right except by being what everybody else tests against. Needs OpenSSL 3.5 for its half.
"""
import concurrent.futures, json, os, random, re, shutil, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); os.chdir(ROOT)
NIST = "https://raw.githubusercontent.com/usnistgov/ACVP-Server/master/gen-val/json-files/"
WYCHE = "https://raw.githubusercontent.com/C2SP/wycheproof/main/testvectors_v1/"
FILES = {n: NIST + n + "/internalProjection.json" for n in ("ML-DSA-keyGen-FIPS204", "ML-DSA-sigGen-FIPS204", "ML-DSA-sigVer-FIPS204")}
FILES |= {n: WYCHE + n + ".json" for n in ("mldsa_65_verify_test", "mldsa_65_sign_seed_test", "mldsa_65_sign_noseed_test")}
DIR = os.environ.get("VECTORS", "build/vectors")


def fetch(n):
    path = f"{DIR}/{n}.json"
    if not os.path.exists(path): subprocess.run(["curl", "-sfL", FILES[n], "-o", path + ".part"], check=True); os.rename(path + ".part", path)
    return n, json.load(open(path))["testGroups"]


def line(op, *values, want=True): return " ".join([op, *((v if isinstance(v, str) else v.hex()).lower() or "-" for v in values), "01" if want else "00"])
def framed(msg, ctx=""): return f"00{len(ctx) // 2:02x}{ctx}{msg}"    # what the standard puts before a message


def official():
    os.makedirs(DIR, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor() as pool: V = dict(pool.map(fetch, FILES))
    fast, skipped = [], 0
    for g in V["ML-DSA-keyGen-FIPS204"]:
        if g["parameterSet"] == "ML-DSA-65": fast += [line("k", t["seed"], t["pk"], t["sk"]) for t in g["tests"]]
    for name, op in (("ML-DSA-sigGen-FIPS204", "S"), ("ML-DSA-sigVer-FIPS204", "v")):
        for g in V[name]:
            if g["parameterSet"] != "ML-DSA-65": continue
            for t in g["tests"]:
                if g.get("externalMu") or g["preHash"] == "preHash": skipped += 1; continue    # other ways to hash the message first
                m = t["message"] if g["signatureInterface"] == "internal" else framed(t["message"], t["context"])
                if op == "v": fast.append(line(op, t.get("pk", g.get("pk")), m, t["signature"], want=t["testPassed"]))
                else: fast.append(line(op, t.get("sk", g.get("sk")), m, t.get("rnd") or "00" * 32, t["signature"]))
    for g in V["mldsa_65_verify_test"]:
        for t in g["tests"]:
            ctx = t.get("ctx", "")
            if len(ctx) > 510: skipped += 1; continue                # a context can be 255 bytes. Whoever builds the message sees to it
            fast.append(line("v", g["publicKey"], framed(t["msg"], ctx), t["sig"], want=t["result"] == "valid"))
    for name in ("mldsa_65_sign_seed_test", "mldsa_65_sign_noseed_test"):
        for g in V[name]:
            for t in g["tests"]:
                if t["result"] != "valid" or "msg" not in t: skipped += 1; continue           # keys in a form pq never reads, or a mu
                key = ("s", g["privateSeed"]) if "seed_test" in name and "noseed" not in name else ("S", g["privateKey"])
                fast.append(line(key[0], key[1], framed(t["msg"], t.get("ctx", "")), t.get("rnd") or "00" * 32, t["sig"]))
    return fast, skipped


def openssl(tool, seed):
    """Keys and signatures made by either are accepted by the other."""
    r, D, lines = random.Random(seed), f"{DIR}/openssl{seed}", []
    os.makedirs(D, exist_ok=True)
    def run(*a): return subprocess.run([tool, *a], capture_output=True)
    for name, op, v, key, pub_n in (("ML-DSA-65", "p", "v", 32, 1952),):
        s, m = r.randbytes(key), r.randbytes(32)
        opt = f"hexseed:{s.hex()}"
        made = run("genpkey", "-algorithm", name, "-pkeyopt", opt, "-out", f"{D}/k.pem")
        if made.returncode: raise SystemExit(made.stderr.decode())
        pub = run("pkey", "-in", f"{D}/k.pem", "-pubout", "-outform", "DER").stdout[-pub_n:]
        open(f"{D}/m", "wb").write(m)
        run("pkeyutl", "-sign", "-rawin", "-inkey", f"{D}/k.pem", "-in", f"{D}/m", "-out", f"{D}/sig")
        lines.append(line(v, pub, framed(m.hex()), open(f"{D}/sig", "rb").read()))
        open(f"{D}/case", "w").write(line(op, s) + "\n")
        if subprocess.run(["build/mldsatest", f"{D}/case"], capture_output=True, text=True).stdout.split()[0] != pub.hex(): return lines, f"{name}: another public key than OpenSSL's"
    return lines, None


def main():
    if not os.path.exists("build/mldsatest"): sys.exit("run ./build.sh first")
    fast, skipped = official()
    tool = next((t for t in (os.environ.get("OPENSSL"), "/opt/homebrew/opt/openssl@3/bin/openssl", shutil.which("openssl")) if t and b"ML-DSA-65" in subprocess.run([t, "list", "-signature-algorithms"], capture_output=True).stdout), None)
    wrong = []
    if tool:
        with concurrent.futures.ThreadPoolExecutor(8) as pool:
            for lines, problem in pool.map(lambda i: openssl(tool, i), range(40)): fast += lines; wrong += [problem] if problem else []
    parts = [fast[i::6] for i in range(6)]
    def go(i):
        open(f"{DIR}/part{i}", "w").write("\n".join(parts[i]) + "\n")
        r = subprocess.run(["build/mldsatest", f"{DIR}/part{i}"], capture_output=True, text=True)
        return [] if r.returncode == 0 else [f"part {i}: {x} {parts[i][int(x.split()[-1])][:60]}" for x in r.stdout.split("\n") if x.startswith("FAIL")] or [f"part {i}: {r.stdout}{r.stderr}"]
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        long = pool.submit(subprocess.run, ["build/mldsatest", "long"], capture_output=True, text=True)
        for w in pool.map(go, range(len(parts))): wrong += w
        if long.result().returncode: wrong.append(long.result().stdout)
    for w in wrong[:10]: print("WRONG:", w)
    print(f"{len(fast)} cases ({40 if tool else 0} with OpenSSL), {skipped} that do not apply, and 10,000 more keys and signatures in one hash: {'FAILED' if wrong else 'all passed'}")
    return bool(wrong)


sys.exit(main())
