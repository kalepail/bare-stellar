// What we sign when we call a contract: who may authorize it, what exactly they authorize, and which entries it declares.
#include "../src/base.h"
#include "../src/sys.c"
#include "../src/sha2.c"
#include "../src/curve25519.c"
#include "../src/xdr.c"
#include "../src/strkey.c"
#include "../src/tx.c"
#include "../src/lang.c"
#include "../src/contract.c"

static int failures;
static void check(bool ok, const char *name) { print(ok ? "ok    " : "FAIL  "); print(name); print("\n"); failures += !ok; }
static transaction T;
static program P;
static int times(const u8 *p, usize n) { int k = 0; for (usize i = 0; i + n <= T.w.len; i++) k += equal(T.buf + i, p, n); return k; }

ENTRY {
    (void)argc; (void)argv;
    static const char SOURCE[] = "state balance[address]: amount\n"
        "fn move(from: address, to: address, n: amount) { auth from balance[from] = balance[from] - n balance[to] = balance[to] + n }\n"
        "fn look(who: address) -> amount { return balance[who] }";
    u8 net[32], id[32], seed[32], buf[400];
    char me[57], other[57], *args[3] = {me, other, "7"};
    keypair k, k2;
    network_id(net, "test");
    __builtin_memset(seed, 1, 32); keypair_from_seed(&k, seed); strkey_encode(me, STRKEY_ACCOUNT, k.pub);
    __builtin_memset(seed, 2, 32); keypair_from_seed(&k2, seed); strkey_encode(other, STRKEY_ACCOUNT, k2.pub);
    __builtin_memset(id, 3, 32);
    tx_params p = {.seq = 1, .inclusion_fee = 100};
    copy(p.source, k.pub, 32);
    check(compile(&P, SOURCE, sizeof SOURCE - 1), "the contract compiles");

    check(!contract_call(&T, net, &p, &k, &P, id, "move", 3, args), "the sender can move their own balance");
    writer w = {.p = buf, .cap = sizeof buf}; // this call, spelled out: contract, function, three arguments
    w_u32(&w, 1); w_raw(&w, id, 32); w_var(&w, "move", 4); w_u32(&w, 3);
    w_u32(&w, 18); w_u32(&w, 0); w_u32(&w, 0); w_raw(&w, k.pub, 32); w_u32(&w, 18); w_u32(&w, 0); w_u32(&w, 0); w_raw(&w, k2.pub, 32);
    w_u32(&w, 10); w_u64(&w, 0); w_u64(&w, 7);
    check(times(buf, w.len) == 2, "the authorization names the same contract, function and arguments as the call");
    // An entry is 4 last modified, 4 type, 4 + 36 contract, 44 key, 4 durability, 20 value, 4 + 4 extensions
    // (spec/04). One for each balance.
    check(load32be(T.buf + T.w.len - 76 - 8 - 4) == 2 * 120, "it declares exactly the bytes that two balances take");

    w = (writer){.p = buf, .cap = sizeof buf}; // the ledger key of the sender's balance
    w_u32(&w, 6); w_u32(&w, 1); w_raw(&w, id, 32); w_u32(&w, 18); w_u32(&w, 0); w_u32(&w, 0); w_raw(&w, k.pub, 32); w_u32(&w, 1);
    check(times(buf, w.len) == 1, "the sender's balance is in the footprint");
    args[1] = me;
    check(!contract_call(&T, net, &p, &k, &P, id, "move", 3, args) && times(buf, w.len) == 1, "and only once when they pay themselves: the network refuses a key listed twice");
    check(load32be(T.buf + T.w.len - 76 - 8 - 4) == 120, "which is one balance written");
    args[0] = other;
    check(contract_call(&T, net, &p, &k, &P, id, "move", 3, args) != null, "a call that needs someone else's authorization is not signed");
    check(!contract_call(&T, net, &p, &k, &P, id, "look", 1, args) && load32be(T.buf + T.w.len - 76 - 8 - 4) == 0, "looking at someone else's balance needs nobody's, and writes nothing");
    print(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
