// For timing.py: each part handles a secret that Valgrind takes for undefined, so that it reports every branch and every address that depends on it.
#include "../src/core.c"
static u64 ask(u64 what, const void *p, u64 n) {
    volatile u64 a[6] = {what, (u64)(usize)p, n, 0, 0, 0}; u64 r;
#if defined __aarch64__
    __asm__ volatile("mov x3, %1\n mov x4, %2\n ror x12, x12, #3\n ror x12, x12, #13\n ror x12, x12, #51\n ror x12, x12, #61\n orr x10, x10, x10\n mov %0, x3"
                     : "=r"(r) : "r"(0ull), "r"(a) : "cc", "memory", "x3", "x4");
#else
    __asm__ volatile("rolq $3, %%rdi; rolq $13, %%rdi\n rolq $61, %%rdi; rolq $51, %%rdi\n xchgq %%rbx, %%rbx" : "=d"(r) : "a"(a), "0"(0ull) : "cc", "memory");
#endif
    return r;
}
static void secret(const void *p, u64 n) { ask(0x4d430001, p, n); }
static void open(const void *p, u64 n) { ask(0x4d430002, p, n); }
static void tell(const char *s) { print(s); print("\n"); }
static mldsa_key K; static u8 SIG[MLDSA_SIGNATURE];
ENTRY {
    u8 seed[32], a[32], random[32], msg[66] = {0, 32}, sig[64], shared[32], base[32] = {9};
    char text[57]; keypair k;
    int part = argc > 1 ? argv[1][0] - '0' : 0;
    for (int i = 0; i < 32; i++) seed[i] = (u8)(i * 7 + 1), random[i] = (u8)(i * 3 + 5), msg[34 + i] = msg[2 + i] = (u8)i;
    if (part == 0) { secret(seed, 32); static const u8 T[256] = {1, 2, 3}; volatile u8 v = T[seed[3]]; (void)v; if (seed[5] & 1) tell("control"); }
    if (part == 1) { secret(seed, 32); hmac256(a, seed, "bare ML-DSA-65", 14, null, 0); mldsa_from_seed(&K, a); open(K.pub, sizeof K.pub); open(K.pub_hash, 64); tell("key made"); }
    if (part == 2) for (int n = 0; n < 12; n++) {
        open(seed, 32); mldsa_from_seed(&K, seed); secret(K.key, 32); secret(K.s1, sizeof K.s1); secret(K.s2, sizeof K.s2); secret(K.t0, sizeof K.t0);
        msg[40] = (u8)n; random[0] = (u8)n; secret(random, 32);
        mldsa_sign(SIG, &K, msg, sizeof msg, random); open(SIG, sizeof SIG); open(random, 32);
        if (!mldsa_verify(SIG, K.pub, msg, sizeof msg)) die("bad signature"); tell("signed");
    }
    if (part == 3) { secret(seed, 32); keypair_from_seed(&k, seed); open(k.pub, 32); ed25519_sign(sig, &k, msg, 66); open(sig, 64); tell("ed25519"); }
    if (part == 4) { secret(seed, 32); x25519(shared, seed, base); tell("x25519"); }
    if (part == 5) { strkey_encode(text, STRKEY_SEED, seed); secret(text, 56); if (strkey_decode(a, STRKEY_SEED, text)) tell("read"); }
    if (part == 6) { secret(seed, 32); strkey_encode(text, STRKEY_SEED, seed); tell("written"); }
    return 0;
}
