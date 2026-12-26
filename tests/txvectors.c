// Our transactions against vectors that the official stellar CLI decoded, hashed and verified (spec/03-transaction-bytes.md).
// The signature is deterministic and covers every byte before it, so length + hash + signature is a full comparison.
#include "../src/base.h"
#include "../src/sys.c"
#include "../src/sha2.c"
#include "../src/curve25519.c"
#include "../src/xdr.c"
#include "../src/strkey.c"
#include "../src/walk.c"
#include "../src/tx.c"

static int failures;
static transaction t;
static void check(bool ok, const char *name) { print(ok ? "ok    " : "FAIL  "); print(name); print("\n"); failures += !ok; }
static void expect(const char *name, bool built, usize size, const char *hash, const char *sig) {
    u8 h[32], s[64];
    parse_hex(h, 32, hash);
    parse_hex(s, 64, sig);
    check(built && tx_size(&t) == size && equal(t.hash, h, 32) && equal(t.buf + t.w.len - 64, s, 64), name);
}
ENTRY {
    (void)argc; (void)argv;
    u8 net[32], seed[32], dest[32], salt[32], wasm[81], wasm_hash[32], id[32], want[32], argbuf[64];
    keypair k, k2;
    network_id(net, "Test SDF Network ; September 2015");
    __builtin_memset(seed, 1, 32); keypair_from_seed(&k, seed);
    __builtin_memset(seed, 2, 32); keypair_from_seed(&k2, seed); copy(dest, k2.pub, 32);
    __builtin_memset(salt, 3, 32);
    parse_hex(wasm, 81, "0061736d01000000010a026000017e60017e017e030302000107090201660000016700010a0b02040042020b040020000b001e11636f6e7472616374656e766d6574617630000000000000001e00000000");
    tx_params p = {.seq = 4294967297, .inclusion_fee = 100};
    copy(p.source, k.pub, 32);
    writer args = {.p = argbuf, .cap = sizeof argbuf};

    p.seq++;
    expect("payment", tx_pay(&t, net, &p, &k, dest, 1), 200,
           "35389b78a9d66d32695686dab1d4e6bd6f8aaec7de8a6833e83fcb599b670b7e",
           "51ba95625cbcc963ffcc39a00c2d029c12433d16434a5b97fe10ba01e582e6fa7474d0bb07b83044588ae278192c5d6a7bf33ad1d8860287f41a4ec380a1b709");
    p.seq++;
    expect("upload", tx_upload(&t, net, &p, &k, wasm, 81, wasm_hash, (tx_resources){.instructions = 1500000, .fee = 2000000}), 316,
           "61d00092ea08cf7eee1e20843d17814f8a89227412496f79c7f2e7f13fddaa45",
           "f784249db4f7c6beb91ef33e29dd32f73e0ddbc735f6f650607c9d9e2b08a5cce7001a0c9b9b4452c402f2ac8adb270e10377801f9a6c5d385d6cebdd8477503");
    p.seq++;
    static footprint f;
    holder me = account_of(p.source);
    contract_id(id, net, &me, salt);
    footprint_begin(&f); w_code_key(footprint_add(&f, false), wasm_hash); w_instance_key(footprint_add(&f, true), id);
    expect("create contract", tx_create_contract(&t, net, &p, &k, wasm_hash, salt, 0, &args, &f, (tx_resources){.instructions = 700000, .write_bytes = 104, .fee = 100000}), 520,
           "e3018de2b754de0ce6ab3988e91bf88c7cc88f67f6493f8376b8581ab0b34339",
           "997a882118e89c7727a75e23109582b06041bb769a541cf765e2b6697fc567b702d5a3ae07132f5855ff6477d50fa69260dd73d5874e2ce56785c10c27f4dc07");
    parse_hex(want, 32, "4153a27361055a03b035c7efa0339fb5b700dd98217eb269738b4cb377495b80");
    check(equal(id, want, 32), "contract id");
    char s[57];
    strkey_encode(s, STRKEY_ACCOUNT, k.pub); check(str_eq(s, "GCFIRY65OQE7DFP5KLNS2PF2LVZMUZYJX4OZIEQ36N2IQANUB5XVYOJR"), "G address");
    strkey_encode(s, STRKEY_SEED, k.seed); check(str_eq(s, "SAAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQC5MY") && strkey_decode(want, STRKEY_SEED, s) && equal(want, k.seed, 32), "S address, both ways");
    strkey_encode(s, STRKEY_CONTRACT, id); check(str_eq(s, "CBAVHITTMECVUA5QGXD67IBTT623OAG5TAQX5MTJOOFUZM3XJFNYA72N"), "C address");
    s[20] ^= 1; check(!strkey_decode(want, STRKEY_CONTRACT, s), "a mistyped address is refused");
    // SEP-23's examples of addresses with a number: 0, and 2^63. Then wrong ones like its own: the bit to spare is 1, one and two letters too many, the low 3 bits of the first byte are not 0, a wrong sum.
    #define KEY "7QYNF7SOWQ3GLR2BGMZEHXAVIRZA4KVWLTJJFC7MGXUA74P7UJ"
    static const struct { u8 version; u64 number; const char *text; } NUMBERED[] = {
        {STRKEY_MUXED_ACCOUNT, 0, "MA" KEY "UAAAAAAAAAAAACJUQ"}, {STRKEY_MUXED_ACCOUNT, 1ull << 63, "MA" KEY "VAAAAAAAAAAAAAJLK"},
        {STRKEY_MUXED_CONTRACT, 0, "WA" KEY "UAAAAAAAAAAAAAWWC"}, {STRKEY_MUXED_CONTRACT, 1ull << 63, "WA" KEY "VAAAAAAAAAAAACWJY"}};
    static const char *const WRONG[] = {"MA" KEY "UAAAAAAAAAAAACJUR", "MA" KEY "VAAAAAAAAAAAAAJLKA", "MA" KEY "VAAAAAAAAAAAAAAV75I", "M4" KEY "UAAAAAAAAAAAABIFE", "MA" KEY "UAAAAAAAAAAAACJUO",
        "WA" KEY "UAAAAAAAAAAAAAWWD", "WA" KEY "UAAAAAAAAAAAAAWWCA", "WA" KEY "UAAAAAAAAAAAAAAIOUI", "W4" KEY "UAAAAAAAAAAAADXHW", "WA" KEY "UAAAAAAAAAAAAAWWA"};
    u8 b[40]; bool good = strkey_decode(want, STRKEY_ACCOUNT, "GA" KEY "VSGZ");
    for (usize i = 0; i < countof(NUMBERED); i++) good &= strkey_read(b, 40, NUMBERED[i].version, NUMBERED[i].text) && equal(b, want, 32) && load64be(b + 32) == NUMBERED[i].number && !strkey_read(b, 40, NUMBERED[(i + 2) % 4].version, NUMBERED[i].text) && !strkey_decode(b, NUMBERED[i].version, NUMBERED[i].text);
    check(good, "M and W addresses");
    good = true;
    for (usize i = 0; i < countof(WRONG); i++) good &= !strkey_read(b, 40, WRONG[i][0] == 'W' ? STRKEY_MUXED_CONTRACT : STRKEY_MUXED_ACCOUNT, WRONG[i]);
    check(good, "wrong M and W addresses are refused");
    __builtin_memset(salt, 3, 32);
    p.seq++;
    footprint_begin(&f); w_instance_key(footprint_add(&f, false), id); w_code_key(footprint_add(&f, false), wasm_hash);
    expect("invoke f()", tx_invoke(&t, net, &p, &k, &(invocation){id, "f", 0, &args, null}, false, &f, (tx_resources){.instructions = 400000, .fee = 10000}), 324,
           "07faf7556b9178ba38d7220cc5e2345eb7b2f426c037f0cd88e772f672cb4452",
           "657cb5328110eb51f70ef243f03a7ff556769c8aadef6adbae2b521a3ca7cae1ca112a73f2c8d6049ab1a07fc578b4e71cf737d9a28010f05cdb584ed1a47b05");
    p.seq++;
    w_u32(&args, SCV_U32); w_u32(&args, 7);
    expect("invoke g(7)", tx_invoke(&t, net, &p, &k, &(invocation){id, "g", 1, &args, null}, false, &f, (tx_resources){.instructions = 400000, .fee = 10000}), 332,
           "d3f35bffe1285e4a3be61c207dadda2db6413794b18dec6dd6b00996f8602fe8",
           "350234724b9c43503aa692ca7a519ffa80ebf86646392f149846fbadbb860c7212703edaa5e3950253b1ef493db3446e9586770328a8a37082b34a8190699200");
    p.max_ledger = 6402632; p.seq = (6402631ll << 32) + 1;
    bool built = tx_pay(&t, net, &p, &k, dest, 1);
    expect("payment without knowing the sequence number", built, 244,
           "495a9b0ad6fcc432f0cffd4fc9c1b8851cc4023df54bdd1a3c7869dd5f897a4d",
           "18d855a9742cd992712f6579d98a7fe829be6014adbf8d8491cc514f6a2c8542285d2a98f27c2179e1fb670688d9d05d6cd246b59f39fc40f2abfa16e22fb802");
    print(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
