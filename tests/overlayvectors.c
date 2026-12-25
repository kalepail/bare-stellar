// The handshake and a consensus message captured from testnet (spec/01 section 10, spec/02 section 8).
#include "../src/base.h"
#include "../src/sys.c"
#include "../src/sha2.c"
#include "../src/curve25519.c"
#include "../src/xdr.c"
#include "../src/strkey.c"
#include "../src/walk.c"
#include "../src/tx.c"
#include "../src/net.c"
#include "../src/overlay.c"
#include "../src/consensus.c"

static int failures;
static void check(bool ok, const char *name) { print(ok ? "ok    " : "FAIL  "); print(name); print("\n"); failures += !ok; }
static void expect(const void *got, const char *hex, const char *name) {
    static u8 want[1024];
    i64 n = parse_hex(want, sizeof want, hex);
    check(n > 0 && equal(got, want, (usize)n), name);
}
ENTRY {
    (void)argc; (void)argv;
    u8 net[32], seed[32], secret[32], nonce[32], pub[32], their_pub[32], their_nonce[32], out[512];
    keypair k;
    session s = {.fd = -1};
    network_id(net, TESTNET.passphrase);
    __builtin_memset(seed, 1, 32); __builtin_memset(secret, 2, 32); __builtin_memset(nonce, 3, 32);
    keypair_from_seed(&k, seed);
    x25519_public(pub, secret);
    usize n = hello_write(out, sizeof out, &k, net, pub, 4102444800, nonce);
    check(n == 292, "hello length");
    expect(out, "800001200000000000000000000000000000000d0000001e0000002b0000002b", "hello start");
    expect(out + 4 + 148, "00000000f4865700000000400665c4ba97419c67216969ae410ec566aa81b29d1b7c894e82ecd6be146abd42bbd34cd6aa3c00a3df336463b844be781d959dad0169dbf35314fe505e6698060303030303030303030303030303030303030303030303030303030303030303", "hello certificate and nonce");
    parse_hex(their_pub, 32, "6272c991d14e5fe5a8dc46b6ca5983e68cf836d597535d303bf748e40ac4583b");
    parse_hex(their_nonce, 32, "629350fd8a02c6718d54aa7aab6cb890f95b0fde103a3cdbd90163c55b2547c7");
    check(session_keys(&s, secret, pub, their_pub, nonce, their_nonce), "session keys");
    expect(s.send_key, "773814d144a134bdeef21ac4e3869b570562f4fe1a325e7f23df08c2ca6e87e5", "key we send with");
    expect(s.recv_key, "ff55180a9974916e8d4aa6652e6bfbdfdc047ef5eb72614b2352aeede727a699", "key we receive with");

    static u8 e[320];
    static observer o;
    ledger_value v;
    parse_hex(e, 320, "00000000d57269d96250f7496d079be2e8351236efffe8d39c2e06bfabb1421f17fc671c000000000061b2a10000000200000001000000a07f8efb8497be2880"
        "cc35034926f4b2c0998eced385f78d8f22031d9c5e11e974000000006b2bdf0f0000000000000003000001a2a35f559400000000d57269d96250f7496d079be2"
        "e8351236efffe8d39c2e06bfabb1421f17fc671c000000404aedcc9d289d4d6302529f1e46e55fc1847cfcd02f8145d3be52dc2fd7208ade74969ddd3bb4683f"
        "9dcbd1e7919be276b13e4b14c36e3aa83b02854458a0220b0000000159d361aef699a1ca165dfcea7ebdedf8f9889c35cf76b35cfcb173cd72a2d66900000040"
        "252a9e3ab98b3bacb7c7d745ac6e7adf440b096b213202e853332673e22a8b3d5ca4628ad44daaf022878c1cff77136827a6df0473d419ddedb2c21faddbb306");
    observer_init(&o, &TESTNET);
    const slot_votes *s_ = &o.slots[6402721 % 64];
    e[60] ^= 1; observe(&o, r_over(e, 320), 1798037263, &v); check(!s_->slot[0], "a forged vote does not count"); e[60] ^= 1;
    observe(&o, r_over(e, 320), 1798037263 + 4000, &v); check(!s_->slot[0], "nor does a real one from another time");
    check(!observe(&o, r_over(e, 320), 1798037263, &v) && s_->slot[0] == 6402721 && !s_->final && v.slot == 6402721 && v.close_time == 1798037263 && !v.empty, "a real vote counts, and one vote is not final");
    print(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
