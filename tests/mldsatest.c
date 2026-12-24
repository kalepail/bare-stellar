// ML-DSA-65, against official vectors.
//
// Without arguments: the "accumulated" vector of github.com/C2SP/CCTV for ML-DSA-65, where one hash covers 100 keys and
// signatures (with "long": 10,000), and a check that changing anything in a signature, a key or a message breaks it.
// With a file: one case per line, which tests/mldsa.py writes from the files of NIST and Wycheproof.
#include "../src/base.h"
#include "../src/sys.c"
#include "../src/sha2.c"
#include "../src/mldsa.c"

static int failures;
static void check(bool ok, const char *name) { print(ok ? "ok    " : "FAIL  "); print(name); print("\n"); failures += !ok; }

// Secret keys as the standard writes them. Only the vectors have them; pq keeps the 32 bytes that everything comes from.
enum { MLDSA_SECRET = 32 + 32 + 64 + (ROWS + COLS) * 128 + ROWS * 416 };
static void secret_to_key(mldsa_key *m, const u8 *b) {
    roots();
    copy(m->pub, b, 32); copy(m->key, b + 32, 32); copy(m->pub_hash, b + 64, 64);
    b += 128;
    for (int i = 0; i < COLS; i++, b += 128) { unpack(&m->s1[i], b, 4, ETA); ntt(&m->s1[i]); }
    for (int i = 0; i < ROWS; i++, b += 128) { unpack(&m->s2[i], b, 4, ETA); ntt(&m->s2[i]); }
    for (int i = 0; i < ROWS; i++, b += 416) { unpack(&m->t0[i], b, 13, 1 << 12); ntt(&m->t0[i]); }
}
static bool same_secret(const mldsa_key *m, const u8 *b) {
    static mldsa_key o;
    secret_to_key(&o, b);
    bool ok = equal(o.pub, m->pub, 32) && equal(o.key, m->key, 32) && equal(o.pub_hash, m->pub_hash, 64);
    for (int j = 0; j < 256; j++) {
        for (int i = 0; i < COLS; i++) ok &= plus(o.s1[i].c[j]) == plus(m->s1[i].c[j]);
        for (int i = 0; i < ROWS; i++) ok &= plus(o.s2[i].c[j]) == plus(m->s2[i].c[j]) && plus(o.t0[i].c[j]) == plus(m->t0[i].c[j]);
    }
    return ok;
}
static void accumulated(u32 count, const char *want, const char *name) {
    static mldsa_key m;
    static u8 sig[MLDSA_SIGNATURE];
    u8 seed[32], zeros[32] = {0}, h[32], w[32];
    shake source, all;
    bool ok = true;
    shake_begin(&source, 168); shake_turn(&source);
    shake_begin(&all, 168);
    while (count--) {
        shake_out(&source, seed, 32);
        mldsa_from_seed(&m, seed);
        mldsa_sign(sig, &m, zeros, 2, zeros);
        ok &= mldsa_verify(sig, m.pub, zeros, 2);
        shake_in(&all, m.pub, sizeof m.pub); shake_in(&all, sig, sizeof sig);
    }
    shake_turn(&all); shake_out(&all, h, 32);
    parse_hex(w, 32, want);
    check(ok && equal(h, w, 32), name);
}
static u64 state = 88172645463325252ull;
static u32 any(u32 n) { state ^= state << 13; state ^= state >> 7; state ^= state << 17; return (u32)((state >> 20) % n); }
static void changed(void) {
    static mldsa_key m;
    static u8 a[MLDSA_SIGNATURE], pub[MLDSA_PUBLIC];
    u8 seed[32], msg[34] = {0}, random[32], one;
    bool good = true, bad = false;
    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < 32; i++) seed[i] = (u8)any(256);
        for (int i = 2; i < 34; i++) msg[i] = (u8)any(256);
        for (int i = 0; i < 32; i++) random[i] = (u8)any(256);
        mldsa_from_seed(&m, seed); mldsa_sign(a, &m, msg, 34, random);
        good &= mldsa_verify(a, m.pub, msg, 34);
        for (int i = 0; i < 300; i++) {
            u32 at = any(sizeof a); one = (u8)(1 << any(8));
            a[at] ^= one; bad |= mldsa_verify(a, m.pub, msg, 34); a[at] ^= one;
            copy(pub, m.pub, sizeof pub); pub[any(sizeof pub)] ^= one; bad |= mldsa_verify(a, pub, msg, 34);
            at = any(34); msg[at] ^= one; bad |= mldsa_verify(a, m.pub, msg, 34); msg[at] ^= one;
        }
        good &= mldsa_verify(a, m.pub, msg, 34);
    }
    check(good, "our own signatures are accepted");
    check(!bad, "2,700 times one bit was changed, and none of those was");
}

// ---- cases from a file: OP then values in hex, - for none, and at the end 1 if it should work ------------------------------

static u8 text[40 << 20], field[6][1 << 17];
static i64 size_of[6];
static bool one_case(const char *line, usize *used) {
    static mldsa_key m;
    static u8 sig[MLDSA_SIGNATURE];
    const char *c = line + 1;
    int n = 0;
    for (; *c == ' '; n++) {
        const char *from = ++c;
        while (*c != ' ' && *c != '\n') c++;
        size_of[n] = 0;
        for (const char *h = from; *from != '-' && h < c; h += 2) { char two[3] = {h[0], h[1], 0}; parse_hex(field[n] + size_of[n]++, 1, two); }
    }
    *used = (usize)(c - line) + 1;
    u8 *f0 = field[0], *f1 = field[1], *f2 = field[2], *f3 = field[3];
    bool want = field[n - 1][0], ok = false;
    switch (line[0]) {
        case 'k': mldsa_from_seed(&m, f0); ok = equal(m.pub, f1, sizeof m.pub) && same_secret(&m, f2); break;           // seed, public, secret
        case 's': mldsa_from_seed(&m, f0); mldsa_sign(sig, &m, f1, (usize)size_of[1], f2); ok = equal(sig, f3, MLDSA_SIGNATURE); break; // seed, message, random, signature
        case 'S': secret_to_key(&m, f0); mldsa_sign(sig, &m, f1, (usize)size_of[1], f2); ok = equal(sig, f3, MLDSA_SIGNATURE); break;
        case 'v': ok = size_of[0] == MLDSA_PUBLIC && size_of[2] == MLDSA_SIGNATURE && mldsa_verify(f2, f0, f1, (usize)size_of[1]); break; // public, message, signature
        case 'p': mldsa_from_seed(&m, f0); print_hex(m.pub, sizeof m.pub); print("\n"); return true;
    }
    return ok == want;
}
ENTRY {
    if (argc == 2 && str_eq(argv[1], "long")) {
        accumulated(10000, "5ff5e196f0b830c3b10a9eb5358e7c98a3a20136cb677f3ae3b90175c3ace329", "ML-DSA-65: 10,000 keys and signatures");
        return failures != 0;
    }
    if (argc == 2) {
        i64 n = read_file(argv[1], text, sizeof text);
        u32 cases = 0;
        for (usize at = 0, used; n > 0 && at < (usize)n; at += used, cases++) if (!one_case((char *)text + at, &used)) { failures++; print("FAIL  case "); print_u64(cases); print("\n"); }
        print_u64(cases); print(failures || !cases ? " cases: FAILED\n" : " cases: all passed\n");
        return failures || !cases;
    }
    accumulated(100, "8358a1843220194417cadbc2651295cd8fc65125b5a5c1a239a16dc8b57ca199", "ML-DSA-65: 100 keys and signatures");
    changed();
    print(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
