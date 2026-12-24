#!/usr/bin/env python3
"""Does the time that signing takes say something about the key? Some 30 seconds.

Valgrind follows the secret bytes through the compiled program, and reports every branch and every memory address that depends on them. Every
report has to be one of those below, which FIPS 204 allows or which show only what is public. Same clang and flags as build/pq (-Oz) and the
tests (-O2), for a 64-bit ARM. Not covered: x86-64, what a browser makes of the WebAssembly, power, and speculation.
Needs LLVM with lld, and Apple's `container`, or Docker with RUN="docker run".
"""
import collections, os, re, shutil, subprocess, sys

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LLVM, RUN = os.environ.get("LLVM", "/opt/homebrew/opt/llvm/bin"), os.environ.get("RUN", "container run").split()
TRIED = "says that a try was thrown away, and by which check. The standard allows it: the next try starts from new randomness"
KEYFILE = "whether the text is a key at all, and how long it is"
MAY = { # a piece of the source line: why
    "if (v < Q) a[r][s]": "the matrix, which is public",
    "if ((b & 15) < 9)": "which random halves of a byte were thrown away while making the key, not what the others are",
    "if (b >> 4 < 9": "the same",
    "do j = shake_byte(&k)": "the challenge, which is in the signature, or belongs to a try that was thrown away",
    "c->c[i] = c->c[j]": "the same", "c->c[j] = 1 - 2": "the same",
    "i < COLS && good": TRIED, "r < ROWS && good": TRIED, "j < 256 && good": TRIED, "if (!good) continue": TRIED,
    "if (v <= GAMMA2": "the hints, which are in the signature. They follow from it and t0, which the standard does not count on being secret",
    "if (count == HINTS)": "the same",
    "while (s[n])": KEYFILE, "bool ok = !bad": KEYFILE, "if (ok) copy(key": KEYFILE,
}
PARTS = ["two planted leaks", "making an ML-DSA key", "12 ML-DSA signatures", "Ed25519: key and signature", "X25519", "reading a key file", "writing a key file"]

shutil.rmtree("build/timing", ignore_errors=True); os.makedirs("build/timing")
for o in ("Oz", "O2"):
    subprocess.run(["clang", "--target=aarch64-linux-gnu", f"-{o}", *"-g -std=c11 -ffreestanding -nostdinc -fno-stack-protector -Wall -Wextra -Werror -Wno-unused-function -static -nostdlib".split(),
                    f"--ld-path={shutil.which('ld.lld')}", "-Wl,--gc-sections", "-Wl,-z,separate-loadable-segments", "-o", f"build/timing/{o}", "tests/timing.c"], check=True)
subprocess.run([*RUN, "--rm", "--platform", "linux/arm64", "-v", f"{os.getcwd()}/build/timing:/w", "debian:trixie-slim", "sh", "-c",
    "(apt-get update && apt-get install -y --no-install-recommends valgrind) >/dev/null 2>&1; cd /w; "
    "for o in Oz O2; do for p in 0 1 2 3 4 5 6; do valgrind --error-limit=no ./$o $p > $o-$p.txt 2>&1 & done; done; wait"], check=True, stderr=subprocess.DEVNULL)

wrong = 0
for o in ("Oz", "O2"):
    for p, name in enumerate(PARTS):
        out = open(f"build/timing/{o}-{p}.txt").read()
        at = sorted(set(re.findall(r"(?:Conditional jump|Use of uninitialised).*\n==\d+==\s+at (0x[0-9A-F]+)", out)))
        found, bad = collections.Counter(), []
        for a in at:
            first = subprocess.run([f"{LLVM}/llvm-symbolizer", f"--obj=build/timing/{o}", a], capture_output=True, text=True, check=True).stdout.split("\n")
            file, line = first[1].rsplit(":", 2)[:2]
            text = open("src/" + os.path.basename(file)).read().split("\n")[int(line) - 1].strip() if "/src/" in file else ""
            why = next((w for piece, w in MAY.items() if piece in text), None)
            if why: found[why] += 1
            else: bad.append(f"{first[0]} {os.path.basename(file)}:{line}  {text}")
        ran = "ERROR SUMMARY" in out and (p == 0 or "\n" + ["", "key made", "signed", "ed25519", "x25519", "read", "written"][p] + "\n" in out)
        good = ran and (len(at) == 2 if p == 0 else not bad)
        wrong += not good
        print("ok   " if good else "WRONG", f"-{o}  {name}: " + ("both found" if p == 0 and good else f"{len(at)} places depend on a secret" if at else "nothing depends on a secret"))
        if p and o == "Oz": [print("         ", w) for w in found]
        if p or not good: [print("      ", b) for b in bad]
print("WRONG" if wrong else "all passed")
sys.exit(wrong > 0)
