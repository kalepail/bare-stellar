// SLH-DSA-SHA2-128s (FIPS 205): signatures made of nothing but SHA-256. To forge one, somebody has to break the hash that every
// address and every ledger on Stellar already depends on.
//
// A one-time key is 35 hash chains, 16 links long: a signature shows each at the place that the message says, and the verifier
// walks the rest. 512 such keys are the leaves of a hash tree, and its root is what the one-time keys of the tree above sign.
// Seven trees on top of each other make 2^63 leaves, so one can be picked at random, and nobody has to remember which are used.
// At the bottom, a leaf signs 14 small trees with 4,096 secrets each, of which the message picks one per tree to show.

enum {
    SLH_N = 16, SLH_LAYERS = 7, SLH_HEIGHT = 9, SLH_CHAINS = 35, SLH_LINKS = 15, SLH_TREES = 14, SLH_DEPTH = 12,
    SLH_LAYER = (SLH_CHAINS + SLH_HEIGHT) * SLH_N, SLH_FEW = SLH_TREES * (1 + SLH_DEPTH) * SLH_N,
    SLH_SIGNATURE = SLH_N + SLH_FEW + SLH_LAYERS * SLH_LAYER,
};
typedef struct { u8 pub[32], secret[16], prf[16]; u32 begun[8]; } slh_key; // pub: a seed and the root. begun: SHA-256 after the seed's block
typedef struct { u8 b[22]; } slh_place;    // of a hash, which goes into it, so that no two are the same: layer, tree, kind, and three numbers
enum { WOTS = 0, WOTS_KEY = 1, TREE = 2, FEW = 3, FEW_ROOTS = 4, WOTS_SECRET = 5, FEW_SECRET = 6 };

static void slh_at(slh_place *p, u32 layer, u64 tree) { zero(p, sizeof *p); p->b[0] = (u8)layer; store64be(p->b + 1, tree); }
static void slh_put(slh_place *p, u8 kind, u32 a, u32 b, u32 c) { p->b[9] = kind; store32be(p->b + 10, a); store32be(p->b + 14, b); store32be(p->b + 18, c); }

static void slh_begin(slh_key *k) {        // the seed is padded to a whole block, so that this is needed only once
    static const u32 iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    u8 b[64] = {0};
    copy(b, k->pub, 16);
    copy(k->begun, iv, 32);
    sha256_block(k->begun, b);
}
static void slh_hash(u8 out[16], const slh_key *k, const slh_place *p, const void *data, usize n) {
    u8 b[64] = {0}, full[32];
    if (n <= 32) {                         // almost always: one block
        u32 h[8];
        copy(h, k->begun, 32);
        copy(b, p->b, 22); copy(b + 22, data, n); b[22 + n] = 0x80; store32be(b + 60, (u32)(64 + 22 + n) * 8);
        sha256_block(h, b);
        for (int i = 0; i < 4; i++) store32be(out + 4 * i, h[i]);
        return;
    }
    sha256_ctx s;
    copy(s.h, k->begun, 32); s.len = 64;
    sha256_update(&s, p->b, 22); sha256_update(&s, data, n);
    sha256_final(&s, full);
    copy(out, full, 16);
}
static void slh_chain(u8 x[16], const slh_key *k, slh_place *p, u32 leaf, u32 chain, u32 from, u32 to) { for (; from < to; from++) { slh_put(p, WOTS, leaf, chain, from); slh_hash(x, k, p, x, 16); } }
static void slh_digits(u8 d[SLH_CHAINS], const u8 msg[16]) { // and three more, which grow when the others shrink
    u32 sum = 0;
    for (int i = 0; i < 32; i++) { d[i] = msg[i / 2] >> (i % 2 ? 0 : 4) & 15; sum += SLH_LINKS - d[i]; }
    d[32] = (u8)(sum >> 8); d[33] = sum >> 4 & 15; d[34] = sum & 15;
}
static void slh_leaf(u8 out[16], const slh_key *k, slh_place *p, u32 leaf) { // a one-time public key
    u8 end[SLH_CHAINS * 16];
    for (u32 i = 0; i < SLH_CHAINS; i++) {
        slh_put(p, WOTS_SECRET, leaf, i, 0);
        slh_hash(end + 16 * i, k, p, k->secret, 16);
        slh_chain(end + 16 * i, k, p, leaf, i, 0, SLH_LINKS);
    }
    slh_put(p, WOTS_KEY, leaf, 0, 0);
    slh_hash(out, k, p, end, sizeof end);
}
static void slh_few_leaf(u8 out[16], const slh_key *k, slh_place *p, u32 leaf, u32 index) {
    slh_put(p, FEW_SECRET, leaf, 0, index);
    slh_hash(out, k, p, k->secret, 16);
    slh_put(p, FEW, leaf, 0, index);
    slh_hash(out, k, p, out, 16);
}
// The root of a tree, and the neighbours on the way up from one of its leaves. few: one of the small trees, number first / 4096.
static void slh_tree(u8 root[16], u8 *beside, const slh_key *k, slh_place *p, u32 height, u32 chosen, bool few, u32 leaf, u32 first) {
    u8 waiting[SLH_DEPTH + 1][16], two[32];
    for (u32 i = 0; i < 1u << height; i++) {
        u8 *node = two + 16;
        if (few) slh_few_leaf(node, k, p, leaf, first + i); else slh_leaf(node, k, p, i);
        u32 h = 0, at = i;
        for (;; h++, at >>= 1) {
            if (h < height && beside && at == (chosen >> h ^ 1)) copy(beside + 16 * h, node, 16);
            if (h == height || !(at & 1)) break;
            copy(two, waiting[h], 16);
            slh_put(p, few ? FEW : TREE, few ? leaf : 0, h + 1, (first >> (h + 1)) + (at >> 1));
            slh_hash(node, k, p, two, 32);
        }
        copy(waiting[h], node, 16);
    }
    copy(root, waiting[height], 16);
}
static void slh_from_parts(slh_key *k, const u8 secret[16], const u8 prf[16], const u8 pub_seed[16]) {
    slh_place p;
    copy(k->secret, secret, 16); copy(k->prf, prf, 16); copy(k->pub, pub_seed, 16);
    slh_begin(k);
    slh_at(&p, SLH_LAYERS - 1, 0);
    slh_tree(k->pub + 16, null, k, &p, SLH_HEIGHT, 0, false, 0, 0);
}
typedef struct { u8 digits[21]; u64 tree; u32 leaf; } slh_choice;
static void slh_choose(slh_choice *c, const u8 r[16], const u8 pub[32], const void *msg, usize n) {
    sha256_ctx s;
    u8 h[32], zeros[4] = {0};
    sha256_init(&s); sha256_update(&s, r, 16); sha256_update(&s, pub, 32); sha256_update(&s, msg, n); sha256_final(&s, h);
    sha256_init(&s); sha256_update(&s, r, 16); sha256_update(&s, pub, 16); sha256_update(&s, h, 32); sha256_update(&s, zeros, 4); sha256_final(&s, h);
    copy(c->digits, h, 21);
    c->tree = load64be(h + 20) & ((1ull << 54) - 1);
    c->leaf = load32be(h + 26) & 511;
}
static u32 slh_digit(const slh_choice *c, u32 i) { const u8 *d = c->digits + i * 3 / 2; return i % 2 ? (d[0] & 15u) << 8 | d[1] : (u32)d[0] << 4 | d[1] >> 4; }

// msg starts as for ML-DSA. Safe for 2^64 signatures. random: 16 fresh bytes, or the public seed for the same signature every time.
static void slh_sign(u8 sig[SLH_SIGNATURE], const slh_key *k, const void *msg, usize n, const u8 random[16]) {
    slh_choice c;
    slh_place p;
    u8 r[32], roots[SLH_TREES * 16], node[16], digit[SLH_CHAINS], prf[32] = {0}, *at = sig + 16;
    copy(prf, k->prf, 16);
    hmac256(r, prf, random, 16, msg, n);
    copy(sig, r, 16);
    slh_choose(&c, sig, k->pub, msg, n);
    slh_at(&p, 0, c.tree);
    for (u32 i = 0; i < SLH_TREES; i++, at += 16 * (1 + SLH_DEPTH)) {
        u32 index = slh_digit(&c, i), first = i << SLH_DEPTH;
        slh_put(&p, FEW_SECRET, c.leaf, 0, first + index);
        slh_hash(at, k, &p, k->secret, 16);
        slh_tree(roots + 16 * i, at + 16, k, &p, SLH_DEPTH, index, true, c.leaf, first);
    }
    slh_put(&p, FEW_ROOTS, c.leaf, 0, 0);
    slh_hash(node, k, &p, roots, sizeof roots);
    for (u32 layer = 0; layer < SLH_LAYERS; layer++, c.leaf = c.tree & 511, c.tree >>= SLH_HEIGHT) {
        slh_at(&p, layer, c.tree);
        slh_digits(digit, node);
        for (u32 i = 0; i < SLH_CHAINS; i++, at += 16) {
            slh_put(&p, WOTS_SECRET, c.leaf, i, 0);
            slh_hash(at, k, &p, k->secret, 16);
            slh_chain(at, k, &p, c.leaf, i, 0, digit[i]);
        }
        slh_tree(node, at, k, &p, SLH_HEIGHT, c.leaf, false, 0, 0);
        at += 16 * SLH_HEIGHT;
    }
    wipe(prf, sizeof prf);
}
static void slh_climb(u8 node[16], const slh_key *k, slh_place *p, const u8 *beside, u32 height, u32 index, u8 kind, u32 leaf) {
    u8 two[32];
    for (u32 h = 0; h < height; h++, index >>= 1) {
        copy(two + (index & 1 ? 16 : 0), node, 16); copy(two + (index & 1 ? 0 : 16), beside + 16 * h, 16);
        slh_put(p, kind, leaf, h + 1, index >> 1);
        slh_hash(node, k, p, two, 32);
    }
}
// 0 if it is not valid. Otherwise 1 + the links it had to walk, which is what makes one more work to check than another.
static u32 slh_verify(const u8 sig[SLH_SIGNATURE], const u8 pub[32], const void *msg, usize n) {
    slh_key k;
    slh_choice c;
    slh_place p;
    u8 roots[SLH_TREES * 16], ends[SLH_CHAINS * 16], node[16], digit[SLH_CHAINS];
    const u8 *at = sig + 16;
    u32 links = 0;
    copy(k.pub, pub, 32);
    slh_begin(&k);
    slh_choose(&c, sig, pub, msg, n);
    slh_at(&p, 0, c.tree);
    for (u32 i = 0; i < SLH_TREES; i++, at += 16 * (1 + SLH_DEPTH)) {
        u32 index = (i << SLH_DEPTH) + slh_digit(&c, i);
        slh_put(&p, FEW, c.leaf, 0, index);
        slh_hash(roots + 16 * i, &k, &p, at, 16);
        slh_climb(roots + 16 * i, &k, &p, at + 16, SLH_DEPTH, index, FEW, c.leaf);
    }
    slh_put(&p, FEW_ROOTS, c.leaf, 0, 0);
    slh_hash(node, &k, &p, roots, sizeof roots);
    for (u32 layer = 0; layer < SLH_LAYERS; layer++, at += SLH_LAYER, c.leaf = c.tree & 511, c.tree >>= SLH_HEIGHT) {
        slh_at(&p, layer, c.tree);
        slh_digits(digit, node);
        copy(ends, at, sizeof ends);
        for (u32 i = 0; i < SLH_CHAINS; i++) { slh_chain(ends + 16 * i, &k, &p, c.leaf, i, digit[i], SLH_LINKS); links += SLH_LINKS - digit[i]; }
        slh_put(&p, WOTS_KEY, c.leaf, 0, 0);
        slh_hash(node, &k, &p, ends, sizeof ends);
        slh_climb(node, &k, &p, at + sizeof ends, SLH_HEIGHT, c.leaf, TREE, 0);
    }
    return equal(node, pub + 16, 16) ? links + 1 : 0;
}
