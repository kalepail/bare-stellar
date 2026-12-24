// Arithmetic mod p = 2^255 - 19, and the two protocols Stellar builds on it:
//   X25519  (RFC 7748) agrees on a session key with a peer.
//   Ed25519 (RFC 8032) signs transactions, the overlay certificate and consensus messages.
// Everything that touches a secret is constant time: no secret-dependent branches or indexes.

typedef struct { u64 v[5]; } fe;             // five 51-bit limbs, least significant first
typedef struct { fe x, y, z, t; } ge;        // x = X/Z, y = Y/Z, x*y = T/Z
typedef struct { fe ypx, ymx, z2, t2d; } gc; // a point prepared for addition: Y+X, Y-X, 2Z, 2dT

#define M51 0x7ffffffffffffull

// tests/selftest.c re-derives each of these from its definition.
static const fe ONE = {{1}};
static const fe D = {{0x34dca135978a3, 0x1a8283b156ebd, 0x5e7a26001c029, 0x739c663a03cbb, 0x52036cee2b6ff}};      // -121665/121666
static const fe D2 = {{0x69b9426b2f159, 0x35050762add7a, 0x3cf44c0038052, 0x6738cc7407977, 0x2406d9dc56dff}};     // 2D
static const fe SQRTM1 = {{0x61b274a0ea0b0, 0xd5a5fc8f189d, 0x7ef5e9cbd0c60, 0x78595a6804c9e, 0x2b8324804fc1d}};   // sqrt(-1)
static const ge BASE = {
    {{0x62d608f25d51a, 0x412a4b4f6592a, 0x75b7171a4b31d, 0x1ff60527118fe, 0x216936d3cd6e5}}, // the even root for y
    {{0x6666666666658, 0x4cccccccccccc, 0x1999999999999, 0x3333333333333, 0x6666666666666}}, // 4/5
    {{1}},
    {{0x68ab3a5b7dda3, 0xeea2a5eadbb, 0x2af8df483c27e, 0x332b375274732, 0x67875f0fd78b7}},
};

// ---- field -------------------------------------------------------------------------------------
// fe_mul and fe_sq accept limbs up to 2^54. Every function leaves limbs below 2^52 except fe_add,
// whose output may reach 2^53 and must not be fed to a second fe_add.

static void fe_carry(fe *h) {
    for (int i = 0; i < 4; i++) { h->v[i + 1] += h->v[i] >> 51; h->v[i] &= M51; }
    h->v[0] += 19 * (h->v[4] >> 51);
    h->v[4] &= M51;
}
static void fe_add(fe *h, const fe *f, const fe *g) { for (int i = 0; i < 5; i++) h->v[i] = f->v[i] + g->v[i]; }
static void fe_sub(fe *h, const fe *f, const fe *g) { // adds 4p first so that no limb goes negative
    h->v[0] = f->v[0] + 0x1fffffffffffb4 - g->v[0];
    for (int i = 1; i < 5; i++) h->v[i] = f->v[i] + 0x1ffffffffffffc - g->v[i];
    fe_carry(h);
}
static void fe_reduce_wide(fe *h, u128 r[5]) {
    for (int i = 0; i < 4; i++) { r[i + 1] += (u64)(r[i] >> 51); h->v[i] = (u64)r[i] & M51; }
    h->v[4] = (u64)r[4] & M51;
    h->v[0] += 19 * (u64)(r[4] >> 51);
    h->v[1] += h->v[0] >> 51;
    h->v[0] &= M51;
}
static void fe_mul(fe *h, const fe *a, const fe *b) {
    const u64 *f = a->v, *g = b->v;
    u64 g1 = 19 * g[1], g2 = 19 * g[2], g3 = 19 * g[3], g4 = 19 * g[4];
    u128 r[5] = {
        (u128)f[0] * g[0] + (u128)f[1] * g4 + (u128)f[2] * g3 + (u128)f[3] * g2 + (u128)f[4] * g1,
        (u128)f[0] * g[1] + (u128)f[1] * g[0] + (u128)f[2] * g4 + (u128)f[3] * g3 + (u128)f[4] * g2,
        (u128)f[0] * g[2] + (u128)f[1] * g[1] + (u128)f[2] * g[0] + (u128)f[3] * g4 + (u128)f[4] * g3,
        (u128)f[0] * g[3] + (u128)f[1] * g[2] + (u128)f[2] * g[1] + (u128)f[3] * g[0] + (u128)f[4] * g4,
        (u128)f[0] * g[4] + (u128)f[1] * g[3] + (u128)f[2] * g[2] + (u128)f[3] * g[1] + (u128)f[4] * g[0],
    };
    fe_reduce_wide(h, r);
}
static void fe_sq(fe *h, const fe *a) {
    const u64 *f = a->v;
    u64 d0 = 2 * f[0], d1 = 2 * f[1], d2 = 2 * f[2], f3 = 19 * f[3], f4 = 19 * f[4];
    u128 r[5] = {
        (u128)f[0] * f[0] + (u128)d1 * f4 + (u128)d2 * f3,
        (u128)d0 * f[1] + (u128)d2 * f4 + (u128)f[3] * f3,
        (u128)d0 * f[2] + (u128)f[1] * f[1] + (u128)(2 * f[3]) * f4,
        (u128)d0 * f[3] + (u128)d1 * f[2] + (u128)f[4] * f4,
        (u128)d0 * f[4] + (u128)d1 * f[3] + (u128)f[2] * f[2],
    };
    fe_reduce_wide(h, r);
}
static void fe_sqn(fe *h, const fe *f, int n) { fe_sq(h, f); while (--n) fe_sq(h, h); }

// z^(2^250 - 1), and z^11 on the way: the shared start of inversion and square root.
static void fe_pow_common(fe *z250, fe *z11, const fe *z) {
    fe a, b, c;
    fe_sq(&a, z);                                    // 2
    fe_sqn(&b, &a, 2); fe_mul(&b, &b, z);            // 9
    fe_mul(z11, &a, &b);                             // 11
    fe_sq(&a, z11); fe_mul(&a, &a, &b);              // 2^5 - 1
    fe_sqn(&b, &a, 5); fe_mul(&a, &b, &a);           // 2^10 - 1
    fe_sqn(&b, &a, 10); fe_mul(&b, &b, &a);          // 2^20 - 1
    fe_sqn(&c, &b, 20); fe_mul(&b, &c, &b);          // 2^40 - 1
    fe_sqn(&b, &b, 10); fe_mul(&a, &b, &a);          // 2^50 - 1
    fe_sqn(&b, &a, 50); fe_mul(&b, &b, &a);          // 2^100 - 1
    fe_sqn(&c, &b, 100); fe_mul(&b, &c, &b);         // 2^200 - 1
    fe_sqn(&b, &b, 50); fe_mul(z250, &b, &a);        // 2^250 - 1
}
static void fe_invert(fe *h, const fe *z) { // z^(p-2) = z^(2^255 - 21)
    fe a, z11;
    fe_pow_common(&a, &z11, z);
    fe_sqn(&a, &a, 5);
    fe_mul(h, &a, &z11);
}
static void fe_pow_p58(fe *h, const fe *z) { // z^((p-5)/8) = z^(2^252 - 3)
    fe a, z11;
    fe_pow_common(&a, &z11, z);
    fe_sqn(&a, &a, 2);
    fe_mul(h, &a, z);
}

static void fe_from_bytes(fe *h, const u8 s[32]) { // ignores the top bit
    u64 a = load64le(s), b = load64le(s + 8), c = load64le(s + 16), d = load64le(s + 24);
    h->v[0] = a & M51;
    h->v[1] = (a >> 51 | b << 13) & M51;
    h->v[2] = (b >> 38 | c << 26) & M51;
    h->v[3] = (c >> 25 | d << 39) & M51;
    h->v[4] = d >> 12 & M51;
}
static void fe_to_bytes(u8 s[32], const fe *f) { // the unique representative below p
    fe h = *f;
    fe_carry(&h);
    fe_carry(&h);
    u64 q = (h.v[0] + 19) >> 51; // becomes 1 exactly when h >= p
    for (int i = 1; i < 5; i++) q = (h.v[i] + q) >> 51;
    h.v[0] += 19 * q;
    for (int i = 0; i < 4; i++) { h.v[i + 1] += h.v[i] >> 51; h.v[i] &= M51; }
    h.v[4] &= M51;
    store64le(s, h.v[0] | h.v[1] << 51);
    store64le(s + 8, h.v[1] >> 13 | h.v[2] << 38);
    store64le(s + 16, h.v[2] >> 26 | h.v[3] << 25);
    store64le(s + 24, h.v[3] >> 39 | h.v[4] << 12);
}
static bool fe_eq(const fe *a, const fe *b) {
    u8 x[32], y[32];
    fe_to_bytes(x, a);
    fe_to_bytes(y, b);
    return equal(x, y, 32);
}
static int fe_is_odd(const fe *f) { u8 s[32]; fe_to_bytes(s, f); return s[0] & 1; }

// ---- X25519 ------------------------------------------------------------------------------------

static void fe_swap_if(fe *a, fe *b, u64 yes) {
    u64 mask = 0 - yes;
    for (int i = 0; i < 5; i++) { u64 t = mask & (a->v[i] ^ b->v[i]); a->v[i] ^= t; b->v[i] ^= t; }
}

static void x25519(u8 out[32], const u8 secret[32], const u8 point[32]) {
    u8 k[32];
    copy(k, secret, 32);
    k[0] &= 248;
    k[31] = (k[31] & 127) | 64;
    fe x1, x2 = ONE, z2 = {{0}}, x3, z3 = ONE;
    fe_from_bytes(&x1, point);
    x3 = x1;
    u64 swap = 0;
    for (int i = 254; i >= 0; i--) {
        u64 bit = k[i >> 3] >> (i & 7) & 1;
        fe_swap_if(&x2, &x3, swap ^ bit);
        fe_swap_if(&z2, &z3, swap ^ bit);
        swap = bit;
        fe a, b, aa, bb, e, c, d, da, cb;
        fe_add(&a, &x2, &z2); fe_sq(&aa, &a);
        fe_sub(&b, &x2, &z2); fe_sq(&bb, &b);
        fe_sub(&e, &aa, &bb);
        fe_add(&c, &x3, &z3);
        fe_sub(&d, &x3, &z3);
        fe_mul(&da, &d, &a);
        fe_mul(&cb, &c, &b);
        fe_add(&x3, &da, &cb); fe_sq(&x3, &x3);
        fe_sub(&z3, &da, &cb); fe_sq(&z3, &z3); fe_mul(&z3, &z3, &x1);
        fe_mul(&x2, &aa, &bb);
        static const fe A24 = {{121665}};
        fe_mul(&z2, &e, &A24); fe_add(&z2, &z2, &aa); fe_mul(&z2, &z2, &e);
    }
    fe_swap_if(&x2, &x3, swap);
    fe_swap_if(&z2, &z3, swap);
    fe_invert(&z2, &z2);
    fe_mul(&x2, &x2, &z2);
    fe_to_bytes(out, &x2);
    wipe(k, sizeof k);
}

static void x25519_public(u8 out[32], const u8 secret[32]) {
    static const u8 nine[32] = {9};
    x25519(out, secret, nine);
}

// ---- Ed25519 group -----------------------------------------------------------------------------

static void ge_double(ge *r, const ge *p) {
    fe a, b, c, e, f, g, h;
    fe_sq(&a, &p->x);
    fe_sq(&b, &p->y);
    fe_sq(&c, &p->z); fe_add(&c, &c, &c);
    fe_add(&h, &a, &b);
    fe_add(&e, &p->x, &p->y); fe_sq(&e, &e); fe_sub(&e, &h, &e);
    fe_sub(&g, &a, &b);
    fe_add(&f, &c, &g);
    fe_mul(&r->x, &e, &f);
    fe_mul(&r->y, &g, &h);
    fe_mul(&r->t, &e, &h);
    fe_mul(&r->z, &f, &g);
}
static void ge_add(ge *r, const ge *p, const gc *q) { // complete: also right for P+P and P+0
    fe a, b, c, d, e, f, g, h;
    fe_sub(&a, &p->y, &p->x); fe_mul(&a, &a, &q->ymx);
    fe_add(&b, &p->y, &p->x); fe_mul(&b, &b, &q->ypx);
    fe_mul(&c, &p->t, &q->t2d);
    fe_mul(&d, &p->z, &q->z2);
    fe_sub(&e, &b, &a);
    fe_sub(&f, &d, &c);
    fe_add(&g, &d, &c);
    fe_add(&h, &b, &a);
    fe_mul(&r->x, &e, &f);
    fe_mul(&r->y, &g, &h);
    fe_mul(&r->t, &e, &h);
    fe_mul(&r->z, &f, &g);
}
static void gc_from_ge(gc *r, const ge *p) {
    fe_add(&r->ypx, &p->y, &p->x);
    fe_sub(&r->ymx, &p->y, &p->x);
    fe_add(&r->z2, &p->z, &p->z);
    fe_mul(&r->t2d, &p->t, &D2);
}
static void ge_to_bytes(u8 s[32], const ge *p) {
    fe zi, x, y;
    fe_invert(&zi, &p->z);
    fe_mul(&x, &p->x, &zi);
    fe_mul(&y, &p->y, &zi);
    fe_to_bytes(s, &y);
    s[31] |= (u8)(fe_is_odd(&x) << 7);
}
// False if s is not the canonical encoding of a curve point.
static bool ge_from_bytes(ge *p, const u8 s[32]) {
    fe u, v, v3, w, check;
    u8 again[32];
    fe_from_bytes(&p->y, s);
    fe_to_bytes(again, &p->y);
    again[31] |= s[31] & 0x80;
    if (!equal(again, s, 32)) return false;
    fe_sq(&u, &p->y);
    fe_mul(&v, &u, &D);
    fe_sub(&u, &u, &ONE);                                     // u = y^2 - 1
    fe_add(&v, &v, &ONE);                                     // v = d y^2 + 1
    fe_sq(&v3, &v); fe_mul(&v3, &v3, &v);                     // v^3
    fe_sq(&w, &v3); fe_mul(&w, &w, &v); fe_mul(&w, &w, &u);   // u v^7
    fe_pow_p58(&w, &w);
    fe_mul(&w, &w, &v3); fe_mul(&p->x, &w, &u);               // x = u v^3 (u v^7)^((p-5)/8)
    fe_sq(&check, &p->x); fe_mul(&check, &check, &v);         // v x^2 must be u or -u
    if (!fe_eq(&check, &u)) {
        fe zero_fe = {{0}}, neg;
        fe_sub(&neg, &zero_fe, &u);
        if (!fe_eq(&check, &neg)) return false;
        fe_mul(&p->x, &p->x, &SQRTM1);
    }
    if (fe_is_odd(&p->x) != s[31] >> 7) {
        fe zero_fe = {{0}};
        if (fe_eq(&p->x, &zero_fe)) return false;
        fe_sub(&p->x, &zero_fe, &p->x);
    }
    p->z = ONE;
    fe_mul(&p->t, &p->x, &p->y);
    return true;
}
static bool ge_is_small_order(const ge *p) {
    ge q;
    fe zero_fe = {{0}};
    ge_double(&q, p); ge_double(&q, &q); ge_double(&q, &q);
    return fe_eq(&q.x, &zero_fe);
}

static void gc_table(gc t[16], const ge *p) { // 0P .. 15P
    ge q = *p;
    t[0] = (gc){ONE, ONE, {{2}}, {{0}}};
    gc_from_ge(&t[1], p);
    for (int i = 2; i < 16; i++) { ge_add(&q, &q, &t[1]); gc_from_ge(&t[i], &q); }
}
static int nibble(const u8 k[32], int i) { return k[i >> 1] >> (4 * (i & 1)) & 15; }

static void ge_mul_base(ge *r, const u8 k[32]) { // constant time: reads the whole table each step
    gc t[16], pick;
    gc_table(t, &BASE);
    *r = (ge){{{0}}, ONE, ONE, {{0}}};
    for (int i = 63; i >= 0; i--) {
        for (int j = 0; j < 4; j++) ge_double(r, r);
        zero(&pick, sizeof pick);
        for (u64 j = 0, want = (u64)nibble(k, i); j < 16; j++) {
            u64 mask = ((j ^ want) - 1) >> 63; // 1 only when j == want
            const u64 *src = (const u64 *)&t[j];
            u64 *dst = (u64 *)&pick;
            for (usize l = 0; l < sizeof(gc) / 8; l++) dst[l] |= src[l] & (0 - mask);
        }
        ge_add(r, r, &pick);
    }
    wipe(&pick, sizeof pick);
}
static void ge_mul_two(ge *r, const u8 a[32], const ge *p, const u8 b[32]) { // aP + bB, public inputs only
    gc tp[16], tb[16];
    gc_table(tp, p);
    gc_table(tb, &BASE);
    *r = (ge){{{0}}, ONE, ONE, {{0}}};
    for (int i = 63; i >= 0; i--) {
        for (int j = 0; j < 4; j++) ge_double(r, r);
        ge_add(r, r, &tp[nibble(a, i)]);
        ge_add(r, r, &tb[nibble(b, i)]);
    }
}

// ---- scalars mod L = 2^252 + C -----------------------------------------------------------------

#define L_C0 0x5812631a5cf5d3edull
#define L_C1 0x14def9dea2f79cd6ull

// Reduces a 512-bit number, 32 bits at a time from the top. If r < L then r*2^32 + w < 2^285, and
// because 2^252 = -C (mod L), subtracting (top bits)*C and adding L back at most once is enough.
static void sc_reduce(u8 out[32], const u64 x[8]) {
    u64 r[4] = {0};
    for (int i = 15; i >= 0; i--) {
        u64 w = x[i >> 1] >> (32 * (i & 1)) & 0xffffffff;
        u64 q = r[3] >> 28;                                   // everything from bit 252 after the shift
        r[3] = ((r[3] << 32) | r[2] >> 32) & 0x0fffffffffffffffull;
        r[2] = r[2] << 32 | r[1] >> 32;
        r[1] = r[1] << 32 | r[0] >> 32;
        r[0] = r[0] << 32 | w;
        u128 m0 = (u128)q * L_C0, m1 = (u128)q * L_C1 + (u64)(m0 >> 64);
        u64 sub[4] = {(u64)m0, (u64)m1, (u64)(m1 >> 64), 0}, borrow = 0;
        for (int j = 0; j < 4; j++) {
            u128 t = (u128)r[j] - sub[j] - borrow;
            r[j] = (u64)t;
            borrow = (u64)(t >> 64) & 1;
        }
        u64 mask = 0 - borrow, add[4] = {L_C0, L_C1, 0, 1ull << 60};
        u128 c = 0;
        for (int j = 0; j < 4; j++) { c += (u128)r[j] + (add[j] & mask); r[j] = (u64)c; c >>= 64; }
    }
    for (int i = 0; i < 4; i++) store64le(out + 8 * i, r[i]);
}
static void sc_reduce_bytes(u8 out[32], const u8 in[64]) {
    u64 x[8];
    for (int i = 0; i < 8; i++) x[i] = load64le(in + 8 * i);
    sc_reduce(out, x);
}
static void sc_mul_add(u8 out[32], const u8 a[32], const u8 b[32], const u8 c[32]) { // a*b + c
    u64 x[8] = {0};
    for (int i = 0; i < 4; i++) x[i] = load64le(c + 8 * i);
    for (int i = 0; i < 4; i++) {
        u64 ai = load64le(a + 8 * i), carry = 0;
        for (int j = 0; j < 4; j++) {
            u128 t = (u128)ai * load64le(b + 8 * j) + x[i + j] + carry;
            x[i + j] = (u64)t;
            carry = (u64)(t >> 64);
        }
        for (int k = i + 4; k < 8; k++) { u128 t = (u128)x[k] + carry; x[k] = (u64)t; carry = (u64)(t >> 64); }
    }
    sc_reduce(out, x);
    wipe(x, sizeof x);
}
static bool sc_is_canonical(const u8 s[32]) { // s < L
    const u64 l[4] = {L_C0, L_C1, 0, 1ull << 60};
    for (int i = 3; i >= 0; i--) {
        u64 v = load64le(s + 8 * i);
        if (v != l[i]) return v < l[i];
    }
    return false;
}

// ---- Ed25519 -----------------------------------------------------------------------------------

typedef struct { u8 seed[32], pub[32]; } keypair;

static void ed25519_expand(u8 h[64], const u8 seed[32]) {
    sha512_ctx c;
    sha512_init(&c);
    sha512_update(&c, seed, 32);
    sha512_final(&c, h);
    h[0] &= 248;
    h[31] = (h[31] & 127) | 64;
    wipe(&c, sizeof c);
}
static void keypair_from_seed(keypair *k, const u8 seed[32]) {
    u8 h[64];
    ge p;
    copy(k->seed, seed, 32);
    ed25519_expand(h, seed);
    ge_mul_base(&p, h);
    ge_to_bytes(k->pub, &p);
    wipe(h, sizeof h);
}
static void ed25519_sign(u8 sig[64], const keypair *k, const void *msg, usize n) {
    u8 h[64], nonce[64], r[32], c[64], ch[32];
    sha512_ctx s;
    ge p;
    ed25519_expand(h, k->seed);
    sha512_init(&s);
    sha512_update(&s, h + 32, 32);
    sha512_update(&s, msg, n);
    sha512_final(&s, nonce);
    sc_reduce_bytes(r, nonce);
    ge_mul_base(&p, r);
    ge_to_bytes(sig, &p);
    sha512_init(&s);
    sha512_update(&s, sig, 32);
    sha512_update(&s, k->pub, 32);
    sha512_update(&s, msg, n);
    sha512_final(&s, c);
    sc_reduce_bytes(ch, c);
    sc_mul_add(sig + 32, ch, h, r);
    wipe(h, sizeof h); wipe(nonce, sizeof nonce); wipe(r, sizeof r); wipe(&p, sizeof p);
}
static bool ed25519_verify(const u8 sig[64], const u8 pub[32], const void *msg, usize n) {
    ge a, r;
    u8 c[64], ch[32], again[32];
    sha512_ctx s;
    if (!sc_is_canonical(sig + 32) || !ge_from_bytes(&a, pub) || ge_is_small_order(&a)) return false;
    if (!ge_from_bytes(&r, sig) || ge_is_small_order(&r)) return false;
    sha512_init(&s);
    sha512_update(&s, sig, 32);
    sha512_update(&s, pub, 32);
    sha512_update(&s, msg, n);
    sha512_final(&s, c);
    sc_reduce_bytes(ch, c);
    fe zero_fe = {{0}};
    fe_sub(&a.x, &zero_fe, &a.x);   // check R == sB - hA
    fe_sub(&a.t, &zero_fe, &a.t);
    ge_mul_two(&r, ch, &a, sig + 32);
    ge_to_bytes(again, &r);
    return equal(again, sig, 32);
}
