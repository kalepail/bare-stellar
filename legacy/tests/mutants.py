#!/usr/bin/env python3
"""Breaks the protection against paying twice in 17 ways, one at a time, and checks that seqtest or liars notices every one.
About two minutes. Works on copies in build/mutants, never on src/.
"""
import concurrent.futures, os, shutil, subprocess, sys

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIR = "build/mutants"
FLAGS = "-std=c11 -O2 -ffreestanding -nostdinc -fno-stack-protector -Wno-unused-function -Wl,-dead_strip".split()
CASES = [ # what is broken, the file, what is there, what takes its place
    ('permission lasts one ledger longer', 'src/pay.c', 'p->max_ledger - 1;', 'p->max_ledger;'),
    ('number does not follow the window', 'src/tx.c', 'store32be(b + 32, max_ledger);', 'store32be(b + 32, 0);'),
    ('number follows only the window', 'src/tx.c', 'copy(b, by->request, 32); store32be', 'zero(b, 32); store32be'),
    ('number follows the sequence number', 'src/pay.c', 'permission_number(&by, p->max_ledger);', '(u64)p->seq;'),
    ('second form not known', 'src/client.c', 'by && form <= 3', 'by && form <= 2'),
    ('first form not known', 'src/client.c', 'u8 form = 2; by', 'u8 form = 3; by'),
    ('others not noticed beforehand', 'src/client.c', 'if (all > ours) c->elsewhere = slot;', ''),
    ('others not noticed on the way', 'src/client.c', 'if (deliveries(set, "W", p->by, p->max_ledger) > mine) r->elsewhere = slot;', ''),
    ('own one counts as somebody else\'s', 'src/client.c', '> mine) r->elsewhere', '> 0) r->elsewhere'),
    ('stops looking one ledger early', 'src/client.c', 'slot < window_end(r->ledger) && !r->elsewhere', 'slot + 1 < window_end(r->ledger) && !r->elsewhere'),
    ('own earlier one not recognized', 'src/client.c', 'by ? c->own[i].delivers != 0 :', 'by ? false :'),
    ('only the first is counted', 'src/walk.c', '&& !s->count++) s->found', '&& !s->count && (s->count = 1)) s->found'),
    ('a lost sequence number counts as the end', 'src/client.c', 'r->dead = !p->by || mine;', 'r->dead = true;'),
    ('what is asked for is not part of the number', 'src/pay.c', 'w_agreed(&w, call, calls);\n    hmac256(by->request', 'hmac256(by->request'),
    ('an own earlier try is somebody else', 'src/client.c', 'other ? deliveries(e, "T", p->by, p->max_ledger) : ours == PRESENT;', 'ours == PRESENT;'),
    ('an own earlier try does not end it', 'src/client.c', 'r->dead = !p->by || mine;', 'r->dead = !p->by;'),
    ('the number can be worked out by anybody', 'src/pay.c', 'm->q->seed, "bare', 'network_zero, "bare'),
]


def one(a):
    i, (what, file, old, new) = a
    d = f"{DIR}/{i}"
    for t in "src", "tests": shutil.copytree(t, f"{d}/{t}", ignore=shutil.ignore_patterns("hostcheck", "compare", "tweet-token"))
    text = open(f"{d}/{file}").read()
    assert text.count(old) == 1, (what, text.count(old))
    open(f"{d}/{file}", "w").write(("static const unsigned char network_zero[32];\n" if "network_zero" in new else "") + text.replace(old, new))
    noticed = []
    for n in "seqtest", "liars":
        subprocess.run(["clang", *FLAGS, "-o", f"{d}/{n}", f"{d}/tests/{n}.c"], check=True)
        if subprocess.run([f"{d}/{n}"], capture_output=True).returncode: noticed.append(n)
    return what, noticed


shutil.rmtree(DIR, ignore_errors=True)
with concurrent.futures.ThreadPoolExecutor(5) as pool: results = list(pool.map(one, enumerate(CASES)))
shutil.rmtree(DIR)
for what, noticed in results: print("noticed by " + " and ".join(noticed) + ":" if noticed else "MISSED:", what)
missed = sum(not n for _, n in results)
print(f"{missed} MISSED" if missed else "all passed")
sys.exit(bool(missed))
