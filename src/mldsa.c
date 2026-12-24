// ML-DSA-65 (FIPS 204): signatures that a quantum computer is not known to break. Stellar verifies them since protocol 30.
//
// What is hidden is short vectors s1 and s2. What is public is a matrix A and t = A s1 + s2. All entries are polynomials with
// 256 coefficients modulo Q. A signature is z = y + c s1, where y is random and c comes from the message. z would say something
// about s1, so a z that is too large is thrown away and another y is tried, about five times on average.
//
// Nothing here branches on a secret or uses one as an index, except on the fate of a try that is thrown away, as the standard allows.

// ---- SHAKE128 and SHAKE256 (FIPS 202) ----------------------------------------------------------------------------------

typedef struct { u64 s[25]; u32 at, rate; } shake;

static void keccak(u64 s[25]) {
    u64 c[5], t;
    u32 lfsr = 1;
    for (int round = 0; round < 24; round++) {
        for (int x = 0; x < 5; x++) c[x] = s[x] ^ s[x + 5] ^ s[x + 10] ^ s[x + 15] ^ s[x + 20];
        for (int x = 0; x < 5; x++) { t = c[(x + 4) % 5] ^ ror64(c[(x + 1) % 5], 63); for (int y = 0; y < 25; y += 5) s[x + y] ^= t; }
        t = s[1];
        for (int i = 0, x = 1, y = 0; i < 24; i++) { // turns and moves the words along one path
            int next = (2 * x + 3 * y) % 5, turn = (i + 1) * (i + 2) / 2 % 64;       // never 0
            x = y; y = next;
            u64 kept = s[x + 5 * y];
            s[x + 5 * y] = ror64(t, 64 - turn);
            t = kept;
        }
        for (int y = 0; y < 25; y += 5) {
            copy(c, s + y, 40);
            for (int x = 0; x < 5; x++) s[x + y] = c[x] ^ (~c[(x + 1) % 5] & c[(x + 2) % 5]);
        }
        for (int j = 0; j < 7; j++) { // the round constant, one bit at a time
            if (lfsr & 1) s[0] ^= 1ull << ((1 << j) - 1);
            lfsr = lfsr << 1 ^ (lfsr >> 7) * 0x171;
        }
    }
}
static void shake_begin(shake *k, u32 rate) { zero(k, sizeof *k); k->rate = rate; }
static void shake_in(shake *k, const void *data, usize n) {
    for (const u8 *p = data; n--; p++) {
        k->s[k->at / 8] ^= (u64)*p << 8 * (k->at % 8);
        if (++k->at == k->rate) { keccak(k->s); k->at = 0; }
    }
}
static void shake_turn(shake *k) { // from taking in to giving out
    k->s[k->at / 8] ^= 0x1full << 8 * (k->at % 8);
    k->s[k->rate / 8 - 1] ^= 1ull << 63;
    k->at = k->rate;
}
static u8 shake_byte(shake *k) {
    if (k->at == k->rate) { keccak(k->s); k->at = 0; }
    u8 b = (u8)(k->s[k->at / 8] >> 8 * (k->at % 8));
    k->at++;
    return b;
}
static void shake_out(shake *k, u8 *out, usize n) { while (n--) *out++ = shake_byte(k); }

// ---- polynomials modulo Q ----------------------------------------------------------------------------------------------

enum {
    Q = 8380417, ROWS = 6, COLS = 5, ETA = 4, ONES = 49, BETA = ONES * ETA, GAMMA1 = 1 << 19, GAMMA2 = (Q - 1) / 32, HINTS = 55, DROPPED = 13,
    MLDSA_PUBLIC = 32 + ROWS * 320, MLDSA_CHALLENGE = 48, MLDSA_SIGNATURE = MLDSA_CHALLENGE + COLS * 640 + HINTS + ROWS,
};
typedef struct { i32 c[256]; } poly;

static i32 mont(i64 a) { i32 t = (i32)((u32)a * 58728449u); return (i32)((a - (i64)t * Q) >> 32); } // a / 2^32, between -Q and Q
static i32 near(i32 a) { return a - ((a + (1 << 22)) >> 23) * Q; }                                 // to within 6.3 million of 0
static i32 plus(i32 a) { a = near(a); return a + (a >> 31 & Q); }                                  // to 0..Q-1

static i32 ROOT[256];                      // powers of the 512th root of unity 1753, times 2^32, in the order the transform uses them
static void roots(void) {
    if (ROOT[0]) return;
    i64 power[256];
    power[0] = 4193792;                    // 2^32 modulo Q
    for (int i = 1; i < 256; i++) power[i] = power[i - 1] * 1753 % Q;
    for (int i = 0; i < 256; i++) { int r = 0; for (int b = 0; b < 8; b++) r |= (i >> b & 1) << (7 - b); ROOT[i] = (i32)(power[r] > Q / 2 ? power[r] - Q : power[r]); }
}
static void ntt(poly *p) {
    for (int len = 128, k = 0; len; len >>= 1)
        for (int start = 0; start < 256; start += 2 * len) {
            i32 z = ROOT[++k];
            for (int j = start; j < start + len; j++) { i32 t = mont((i64)z * p->c[j + len]); p->c[j + len] = p->c[j] - t; p->c[j] += t; }
        }
}
static void ntt_back(poly *p) {            // and times 2^32, which takes back what one mont() took away
    for (int i = 0; i < 256; i++) p->c[i] = near(p->c[i]);
    for (int len = 1, k = 256; len < 256; len <<= 1)
        for (int start = 0; start < 256; start += 2 * len) {
            i32 z = -ROOT[--k];
            for (int j = start; j < start + len; j++) { i32 t = p->c[j]; p->c[j] = t + p->c[j + len]; p->c[j + len] = mont((i64)z * (t - p->c[j + len])); }
        }
    for (int i = 0; i < 256; i++) p->c[i] = mont((i64)41978 * p->c[i]);
}
static void times(poly *out, const poly *a, const poly *b) { for (int i = 0; i < 256; i++) out->c[i] = mont((i64)a->c[i] * b->c[i]); }
static bool within(i32 limit, const poly *p) { // is every coefficient closer to 0 than that? They must be near 0 already
    u32 over = 0;
    for (int i = 0; i < 256; i++) { i32 a = p->c[i], size = (a ^ a >> 31) - (a >> 31); over |= (u32)(limit - 1 - size) >> 31; }
    return !over;
}
// Splits a into 2 GAMMA2 times the result, which is 0 to 15, and a rest around 0.
static i32 split(i32 a, i32 *rest) {
    i32 high = (((a + 127) >> 7) * 1025 + (1 << 21)) >> 22 & 15;
    *rest = a - high * 2 * GAMMA2;
    *rest -= ((Q - 1) / 2 - *rest) >> 31 & Q;
    return high;
}
static void pack(u8 *out, const poly *p, int bits, i32 from) { // from - coefficient, or the coefficient if from is 0
    u64 held = 0;
    for (int i = 0, n = 0; i < 256; i++) for (held |= (u64)(u32)(from ? from - p->c[i] : p->c[i]) << n, n += bits; n >= 8; n -= 8, held >>= 8) *out++ = (u8)held;
}
static void unpack(poly *p, const u8 *in, int bits, i32 from) {
    u64 held = 0;
    for (int i = 0, n = 0; i < 256; i++) {
        for (; n < bits; n += 8) held |= (u64)*in++ << n;
        i32 v = (i32)(held & ((1u << bits) - 1));
        p->c[i] = from ? from - v : v;
        held >>= bits; n -= bits;
    }
}

// ---- what comes out of hashing -----------------------------------------------------------------------------------------

static void matrix(poly a[ROWS][COLS], const u8 rho[32]) { // of numbers below Q, taken to be transformed already
    for (u8 r = 0; r < ROWS; r++) for (u8 s = 0; s < COLS; s++) {
        shake k;
        shake_begin(&k, 168);
        shake_in(&k, rho, 32); shake_in(&k, &s, 1); shake_in(&k, &r, 1);
        shake_turn(&k);
        for (int i = 0; i < 256; ) {
            i32 v = shake_byte(&k);
            v |= shake_byte(&k) << 8;
            v |= (shake_byte(&k) & 127) << 16;
            if (v < Q) a[r][s].c[i++] = v;
        }
    }
}
static void numbered(shake *k, const u8 seed[64], u32 n) { u8 b[2] = {(u8)n, (u8)(n >> 8)}; shake_begin(k, 136); shake_in(k, seed, 64); shake_in(k, b, 2); shake_turn(k); }
static void short_vector(poly *p, int count, const u8 seed[64], u32 n) { // coefficients from -ETA to ETA
    for (; count--; p++) {
        shake k;
        numbered(&k, seed, n++);
        for (int i = 0; i < 256; ) {
            u8 b = shake_byte(&k);
            if ((b & 15) < 9) p->c[i++] = ETA - (b & 15);
            if (b >> 4 < 9 && i < 256) p->c[i++] = ETA - (b >> 4);
        }
        wipe(&k, sizeof k);
    }
}
static void ball(poly *c, const u8 *challenge) { // ONES coefficients of 1 or -1, the rest 0
    shake k;
    u8 b[8], j;
    shake_begin(&k, 136); shake_in(&k, challenge, MLDSA_CHALLENGE); shake_turn(&k);
    shake_out(&k, b, 8);
    u64 signs = load64le(b);
    zero(c, sizeof *c);
    for (int i = 256 - ONES; i < 256; i++, signs >>= 1) {
        do j = shake_byte(&k); while (j > i);
        c->c[i] = c->c[j];
        c->c[j] = 1 - 2 * (i32)(signs & 1);
    }
}
static void challenge_of(u8 *out, const u8 mu[64], const poly high[ROWS]) {
    shake k;
    u8 b[128];
    shake_begin(&k, 136); shake_in(&k, mu, 64);
    for (int r = 0; r < ROWS; r++) { pack(b, &high[r], 4, 0); shake_in(&k, b, sizeof b); }
    shake_turn(&k); shake_out(&k, out, MLDSA_CHALLENGE);
}

// ---- keys, signing, verifying ------------------------------------------------------------------------------------------

typedef struct { u8 pub[MLDSA_PUBLIC], key[32], pub_hash[64]; poly s1[COLS], s2[ROWS], t0[ROWS]; } mldsa_key; // the last three transformed

static void mldsa_from_seed(mldsa_key *m, const u8 seed[32]) {
    static poly a[ROWS][COLS];
    u8 b[128], size[2] = {ROWS, COLS};
    shake k;
    poly t, p;
    roots();
    shake_begin(&k, 136); shake_in(&k, seed, 32); shake_in(&k, size, 2); shake_turn(&k); shake_out(&k, b, 128);
    copy(m->pub, b, 32); copy(m->key, b + 96, 32);
    matrix(a, m->pub);
    short_vector(m->s1, COLS, b + 32, 0); short_vector(m->s2, ROWS, b + 32, COLS);
    for (int i = 0; i < COLS; i++) ntt(&m->s1[i]);
    for (int r = 0; r < ROWS; r++) {
        zero(&t, sizeof t);
        for (int i = 0; i < COLS; i++) { times(&p, &a[r][i], &m->s1[i]); for (int n = 0; n < 256; n++) t.c[n] += p.c[n]; }
        ntt_back(&t);
        for (int n = 0; n < 256; n++) {    // the low 13 bits stay secret, because the public key is shorter without them
            i32 v = plus(t.c[n] + m->s2[r].c[n]), high = (v + (1 << (DROPPED - 1)) - 1) >> DROPPED;
            m->t0[r].c[n] = v - (high << DROPPED);
            t.c[n] = high;
        }
        pack(m->pub + 32 + 320 * r, &t, 10, 0);
        ntt(&m->t0[r]); ntt(&m->s2[r]);
    }
    shake_begin(&k, 136); shake_in(&k, m->pub, MLDSA_PUBLIC); shake_turn(&k); shake_out(&k, m->pub_hash, 64);
    wipe(b, sizeof b); wipe(&k, sizeof k); wipe(&t, sizeof t); wipe(&p, sizeof p);
}
static void message_hash(u8 mu[64], const u8 pub_hash[64], const void *msg, usize n) {
    shake k;
    shake_begin(&k, 136); shake_in(&k, pub_hash, 64); shake_in(&k, msg, n); shake_turn(&k); shake_out(&k, mu, 64);
}
// msg: starts with what the standard puts before every message, two zeros when there is no context. random: 32 fresh bytes, which
// make it harder to learn the key by disturbing the computer while it signs. With zeros it is the same signature every time.
static void mldsa_sign(u8 sig[MLDSA_SIGNATURE], const mldsa_key *m, const void *msg, usize n, const u8 random[32]) {
    static poly a[ROWS][COLS], y[COLS], z[COLS], high[ROWS], low[ROWS];
    u8 mu[64], seed[64];
    shake k;
    poly c, p, t;
    roots();
    matrix(a, m->pub);
    message_hash(mu, m->pub_hash, msg, n);
    shake_begin(&k, 136); shake_in(&k, m->key, 32); shake_in(&k, random, 32); shake_in(&k, mu, 64); shake_turn(&k); shake_out(&k, seed, 64);
    for (u32 tries = 0; ; tries += COLS) {
        for (u32 i = 0; i < COLS; i++) {
            u8 b[640];
            numbered(&k, seed, tries + i); shake_out(&k, b, sizeof b);
            unpack(&y[i], b, 20, GAMMA1);
            z[i] = y[i]; ntt(&z[i]);
            wipe(b, sizeof b);
        }
        for (int r = 0; r < ROWS; r++) {
            zero(&t, sizeof t);
            for (int i = 0; i < COLS; i++) { times(&p, &a[r][i], &z[i]); for (int j = 0; j < 256; j++) t.c[j] += p.c[j]; }
            ntt_back(&t);
            for (int j = 0; j < 256; j++) high[r].c[j] = split(plus(t.c[j]), &low[r].c[j]);
        }
        challenge_of(sig, mu, high);
        ball(&c, sig); ntt(&c);
        bool good = true;
        for (int i = 0; i < COLS && good; i++) {
            times(&z[i], &c, &m->s1[i]); ntt_back(&z[i]);
            for (int j = 0; j < 256; j++) z[i].c[j] = near(z[i].c[j] + y[i].c[j]);
            good = within(GAMMA1 - BETA, &z[i]);
        }
        for (int r = 0; r < ROWS && good; r++) {
            times(&t, &c, &m->s2[r]); ntt_back(&t);
            for (int j = 0; j < 256; j++) low[r].c[j] = near(low[r].c[j] - t.c[j]);
            good = within(GAMMA2 - BETA, &low[r]);
        }
        // The verifier does not know t0. The hints tell it where that makes a difference.
        u8 *hints = sig + MLDSA_CHALLENGE + COLS * 640;
        u32 count = 0;
        zero(hints, HINTS + ROWS);
        for (int r = 0; r < ROWS && good; r++) {
            times(&t, &c, &m->t0[r]); ntt_back(&t);
            for (int j = 0; j < 256; j++) t.c[j] = near(t.c[j]);
            good = within(GAMMA2, &t);
            for (int j = 0; j < 256 && good; j++) {
                i32 v = low[r].c[j] + t.c[j];
                if (v <= GAMMA2 && (v > -GAMMA2 || (v == -GAMMA2 && !high[r].c[j]))) continue;
                if (count == HINTS) good = false; else hints[count++] = (u8)j;
            }
            hints[HINTS + r] = (u8)count;
        }
        if (!good) continue;
        for (int i = 0; i < COLS; i++) pack(sig + MLDSA_CHALLENGE + 640 * i, &z[i], 20, GAMMA1);
        break;
    }
    wipe(y, sizeof y); wipe(z, sizeof z); wipe(low, sizeof low); wipe(seed, sizeof seed); wipe(&k, sizeof k); wipe(&t, sizeof t); wipe(&p, sizeof p);
}
static bool mldsa_verify(const u8 sig[MLDSA_SIGNATURE], const u8 pub[MLDSA_PUBLIC], const void *msg, usize n) {
    static poly a[ROWS][COLS], z[COLS], high[ROWS];
    const u8 *hints = sig + MLDSA_CHALLENGE + COLS * 640;
    u8 mu[64], hash[64], again[MLDSA_CHALLENGE];
    shake k;
    poly c, p, t;
    u32 at = 0;
    roots();
    for (int i = 0; i < COLS; i++) { unpack(&z[i], sig + MLDSA_CHALLENGE + 640 * i, 20, GAMMA1); if (!within(GAMMA1 - BETA, &z[i])) return false; ntt(&z[i]); }
    matrix(a, pub);
    shake_begin(&k, 136); shake_in(&k, pub, MLDSA_PUBLIC); shake_turn(&k); shake_out(&k, hash, 64);
    message_hash(mu, hash, msg, n);
    ball(&c, sig); ntt(&c);
    for (int r = 0; r < ROWS; r++) {
        unpack(&t, pub + 32 + 320 * r, 10, 0);
        for (int j = 0; j < 256; j++) t.c[j] <<= DROPPED;
        ntt(&t); times(&t, &c, &t);
        for (int j = 0; j < 256; j++) t.c[j] = -t.c[j];
        for (int i = 0; i < COLS; i++) { times(&p, &a[r][i], &z[i]); for (int j = 0; j < 256; j++) t.c[j] += p.c[j]; }
        ntt_back(&t);
        u32 end = hints[HINTS + r];
        if (end < at || end > HINTS) return false;
        for (int j = 0; j < 256; j++) {
            i32 low, h = split(plus(t.c[j]), &low);
            if (at < end && hints[at] == j) { h = (low > 0 ? h + 1 : h - 1) & 15; at++; if (at < end && hints[at] <= hints[at - 1]) return false; }
            high[r].c[j] = h;
        }
        if (at != end) return false;       // the places have to be in order, so that there is one way to write them
    }
    while (at < HINTS) if (hints[at++]) return false;
    challenge_of(again, mu, high);
    return equal(again, sig, MLDSA_CHALLENGE);
}
