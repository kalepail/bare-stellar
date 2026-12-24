// SHA-256 and SHA-512 (FIPS 180-4), HMAC-SHA-256 (RFC 2104).
// Stellar uses SHA-256 for every hash in the protocol. SHA-512 exists only inside Ed25519.

typedef struct { u32 h[8]; u64 len; u8 buf[64]; } sha256_ctx;
typedef struct { u64 h[8]; u64 len; u8 buf[128]; } sha512_ctx;

static const u64 SHA_K[80] = {
    0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538,
    0x59f111f1b605d019, 0x923f82a4af194f9b, 0xab1c5ed5da6d8118, 0xd807aa98a3030242, 0x12835b0145706fbe,
    0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2, 0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235,
    0xc19bf174cf692694, 0xe49b69c19ef14ad2, 0xefbe4786384f25e3, 0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65,
    0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5, 0x983e5152ee66dfab,
    0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725,
    0x06ca6351e003826f, 0x142929670a0e6e70, 0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed,
    0x53380d139d95b3df, 0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b,
    0xa2bfe8a14cf10364, 0xa81a664bbc423001, 0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218,
    0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8, 0x19a4c116b8d2d0c8, 0x1e376c085141ab53,
    0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb, 0x5b9cca4f7763e373,
    0x682e6ff3d6b2b8a3, 0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec,
    0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b, 0xca273eceea26619c,
    0xd186b8c721c0c207, 0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6,
    0x113f9804bef90dae, 0x1b710b35131c471b, 0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc,
    0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a, 0x5fcb6fab3ad6faec, 0x6c44198c4a475817,
};

static inline u32 ror32(u32 x, int n) { return x >> n | x << (32 - n); }
static inline u64 ror64(u64 x, int n) { return x >> n | x << (64 - n); }

static void sha256_block(u32 h[8], const u8 *p) {
    u32 w[64], s[8];
    for (int i = 0; i < 16; i++) w[i] = load32be(p + 4 * i);
    for (int i = 16; i < 64; i++) {
        u32 a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + (ror32(a, 7) ^ ror32(a, 18) ^ a >> 3) + w[i - 7] + (ror32(b, 17) ^ ror32(b, 19) ^ b >> 10);
    }
    copy(s, h, 32);
    for (int i = 0; i < 64; i++) {
        // SHA-256's round constants are the top halves of the first 64 of SHA-512's.
        u32 t1 = s[7] + (ror32(s[4], 6) ^ ror32(s[4], 11) ^ ror32(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + (u32)(SHA_K[i] >> 32) + w[i];
        u32 t2 = (ror32(s[0], 2) ^ ror32(s[0], 13) ^ ror32(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3] + t1;
        s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; s[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) h[i] += s[i];
}

static void sha512_block(u64 h[8], const u8 *p) {
    u64 w[80], s[8];
    for (int i = 0; i < 16; i++) w[i] = load64be(p + 8 * i);
    for (int i = 16; i < 80; i++) {
        u64 a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + (ror64(a, 1) ^ ror64(a, 8) ^ a >> 7) + w[i - 7] + (ror64(b, 19) ^ ror64(b, 61) ^ b >> 6);
    }
    copy(s, h, 64);
    for (int i = 0; i < 80; i++) {
        u64 t1 = s[7] + (ror64(s[4], 14) ^ ror64(s[4], 18) ^ ror64(s[4], 41)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + SHA_K[i] + w[i];
        u64 t2 = (ror64(s[0], 28) ^ ror64(s[0], 34) ^ ror64(s[0], 39)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3] + t1;
        s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; s[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) h[i] += s[i];
}

static void sha256_init(sha256_ctx *c) {
    static const u32 iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    copy(c->h, iv, 32);
    c->len = 0;
}

static void sha512_init(sha512_ctx *c) {
    static const u64 iv[8] = {0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1,
                              0x510e527fade682d1, 0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179};
    copy(c->h, iv, 64);
    c->len = 0;
}

#define SHA_UPDATE(NAME, CTX, BLOCK)                                  \
    static void NAME(CTX *c, const void *data, usize n) {             \
        const u8 *p = data;                                           \
        usize used = c->len % sizeof(c->buf);                         \
        c->len += n;                                                  \
        if (used) {                                                   \
            usize take = sizeof(c->buf) - used;                       \
            if (take > n) take = n;                                   \
            copy(c->buf + used, p, take);                             \
            p += take; n -= take;                                     \
            if (used + take < sizeof(c->buf)) return;                 \
            BLOCK(c->h, c->buf);                                      \
        }                                                             \
        for (; n >= sizeof(c->buf); p += sizeof(c->buf), n -= sizeof(c->buf)) BLOCK(c->h, p); \
        if (n) copy(c->buf, p, n);                                    \
    }
SHA_UPDATE(sha256_update, sha256_ctx, sha256_block)
SHA_UPDATE(sha512_update, sha512_ctx, sha512_block)

static void sha256_final(sha256_ctx *c, u8 out[32]) {
    usize used = c->len % 64;
    c->buf[used++] = 0x80;
    if (used > 56) { zero(c->buf + used, 64 - used); sha256_block(c->h, c->buf); used = 0; }
    zero(c->buf + used, 56 - used);
    store64be(c->buf + 56, c->len * 8);
    sha256_block(c->h, c->buf);
    for (int i = 0; i < 8; i++) store32be(out + 4 * i, c->h[i]);
}

static void sha512_final(sha512_ctx *c, u8 out[64]) {
    usize used = c->len % 128;
    c->buf[used++] = 0x80;
    if (used > 112) { zero(c->buf + used, 128 - used); sha512_block(c->h, c->buf); used = 0; }
    zero(c->buf + used, 120 - used);
    store64be(c->buf + 120, c->len * 8);
    sha512_block(c->h, c->buf);
    for (int i = 0; i < 8; i++) store64be(out + 8 * i, c->h[i]);
}

static void sha256(u8 out[32], const void *data, usize n) {
    sha256_ctx c;
    sha256_init(&c);
    sha256_update(&c, data, n);
    sha256_final(&c, out);
}

// Every HMAC key in the overlay is exactly 32 bytes, so longer keys are not handled.
// The message arrives in two parts because the overlay MACs a sequence number and then a body.
static void hmac256(u8 out[32], const u8 key[32], const void *a, usize an, const void *b, usize bn) {
    u8 pad[64];
    sha256_ctx c;
    for (int i = 0; i < 64; i++) pad[i] = (i < 32 ? key[i] : 0) ^ 0x36;
    sha256_init(&c);
    sha256_update(&c, pad, 64);
    if (an) sha256_update(&c, a, an);
    if (bn) sha256_update(&c, b, bn);
    sha256_final(&c, out);
    for (int i = 0; i < 64; i++) pad[i] ^= 0x36 ^ 0x5c;
    sha256_init(&c);
    sha256_update(&c, pad, 64);
    sha256_update(&c, out, 32);
    sha256_final(&c, out);
    wipe(pad, sizeof pad);
    wipe(&c, sizeof c);
}
