// Known-answer tests from the standards, plus a check that every curve constant follows from its definition.
#include "../src/base.h"
#include "../src/sys.c"
#include "../src/sha2.c"
#include "../src/curve25519.c"

static int failures;
static void check(bool ok, const char *name) { print(ok ? "ok    " : "FAIL  "); print(name); print("\n"); failures += !ok; }
static void expect(const void *got, const char *hex, const char *name) {
    u8 want[128];
    i64 n = parse_hex(want, sizeof want, hex);
    check(n > 0 && equal(got, want, (usize)n), name);
}
static void small(fe *f, u64 n) { *f = (fe){{n}}; }

ENTRY {
    u8 out[64], a[64], b[64];
    if (argc == 4 && str_eq(argv[1], "sign")) { // sign <seed> <message>: for checking against another implementation
        static u8 msg[4096];
        keypair k;
        i64 n = parse_hex(msg, sizeof msg, argv[3]);
        if (parse_hex(a, 32, argv[2]) != 32 || n < 0) die("usage: sign <seed hex> <message hex>");
        keypair_from_seed(&k, a);
        ed25519_sign(out, &k, msg, (usize)n);
        print_hex(k.pub, 32); print(" "); print_hex(out, 64); print(ed25519_verify(out, k.pub, msg, (usize)n) ? " valid" : " INVALID");
        x25519_public(b, a); print(" "); print_hex(b, 32); print("\n");
        return 0;
    }

    sha256(out, "abc", 3);
    expect(out, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 abc (FIPS 180-4)");
    sha256(out, "", 0);
    expect(out, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 empty");
    sha256(out, "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56);
    expect(out, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "SHA-256 two blocks");
    sha512_ctx s;
    sha512_init(&s); sha512_update(&s, "a", 1); sha512_update(&s, "bc", 2); sha512_final(&s, out);
    expect(out, "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f", "SHA-512 abc (FIPS 180-4)");
    zero(a, 32); for (int i = 0; i < 20; i++) a[i] = 0x0b; // HMAC pads short keys with zeros, so 20 bytes fit a 32-byte key
    hmac256(out, a, "Hi ", 3, "There", 5);
    expect(out, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", "HMAC-SHA-256 (RFC 4231 case 1)");

    fe f, g, h, zero_fe = {{0}};
    small(&f, 121666); fe_invert(&f, &f); small(&g, 121665); fe_mul(&f, &f, &g); fe_sub(&f, &zero_fe, &f);
    check(fe_eq(&f, &D), "d = -121665/121666");
    fe_add(&g, &f, &f); check(fe_eq(&g, &D2), "2d");
    small(&g, 2); fe_pow_p58(&h, &g); fe_sq(&h, &h); fe_mul(&h, &h, &g); // 2^((p-1)/4) = (2^((p-5)/8))^2 * 2
    check(fe_eq(&h, &SQRTM1), "sqrt(-1) = 2^((p-1)/4)");
    small(&f, 5); fe_invert(&f, &f); small(&g, 4); fe_mul(&f, &f, &g);
    ge p; fe_to_bytes(a, &f);
    check(ge_from_bytes(&p, a) && fe_eq(&p.x, &BASE.x) && fe_eq(&p.y, &BASE.y) && fe_eq(&p.t, &BASE.t), "base point: y = 4/5, x even");
    store64le(a, L_C0); store64le(a + 8, L_C1); store64le(a + 16, 0); store64le(a + 24, 1ull << 60);
    ge_mul_base(&p, a); check(fe_eq(&p.x, &zero_fe) && fe_eq(&p.y, &p.z), "L times the base point is the identity");

    parse_hex(a, 32, "a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4");
    parse_hex(b, 32, "e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c");
    x25519(out, a, b);
    expect(out, "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552", "X25519 (RFC 7748 5.2)");
    zero(a, 32); a[0] = 9; copy(b, a, 32);
    for (int i = 0; i < 1000; i++) { x25519(out, a, b); copy(b, a, 32); copy(a, out, 32); }
    expect(a, "684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51", "X25519 iterated 1000 times (RFC 7748 5.2)");

    static const struct { const char *seed, *pub, *msg, *sig; } ED[] = {
        {"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
         "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
        {"4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb", "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
         "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
        {"c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7", "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
         "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"},
    };
    for (usize i = 0; i < countof(ED); i++) {
        keypair k;
        u8 msg[4];
        i64 n = parse_hex(msg, 4, ED[i].msg);
        parse_hex(a, 32, ED[i].seed);
        keypair_from_seed(&k, a);
        expect(k.pub, ED[i].pub, "Ed25519 public key (RFC 8032 7.1)");
        ed25519_sign(out, &k, msg, (usize)n);
        expect(out, ED[i].sig, "Ed25519 signature (RFC 8032 7.1)");
        check(ed25519_verify(out, k.pub, msg, (usize)n), "Ed25519 verifies");
        bool caught = true;
        for (int bit = 0; bit < 512; bit++) { out[bit >> 3] ^= 1 << (bit & 7); caught &= !ed25519_verify(out, k.pub, msg, (usize)n); out[bit >> 3] ^= 1 << (bit & 7); }
        check(caught, "Ed25519 rejects every single-bit change to the signature");
        static const u8 L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14, [31] = 0x10};
        u32 carry = 0;
        for (int j = 0; j < 32; j++) { carry += out[32 + j] + L[j]; out[32 + j] = (u8)carry; carry >>= 8; }
        check(!ed25519_verify(out, k.pub, msg, (usize)n), "Ed25519 rejects the same signature with the group order added to S");
    }
    // Signatures that satisfy the equation without anybody's secret: S = 1 and R = B, under a key that is the zero point.
    u8 nobody[32] = {1}, twice[32], easy[64] = {0x58};
    ge zero_point;
    __builtin_memset(easy + 1, 0x66, 31); easy[32] = 1;
    check(!ed25519_verify(easy, nobody, "x", 1), "Ed25519 rejects a key of small order");
    __builtin_memset(twice, 0xff, 32); twice[0] = 0xee; twice[31] = 0x7f;  // p + 1, a second way to write that point
    check(ge_from_bytes(&zero_point, nobody) && !ge_from_bytes(&zero_point, twice), "a point has only one accepted encoding");
    __builtin_memset(a, 0xaa, 32); wipe(a, 32);
    bool gone = true;
    for (int i = 0; i < 32; i++) gone &= a[i] == 0;
    check(gone, "wipe erases");
    print(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
