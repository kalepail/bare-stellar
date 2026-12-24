// Can someone make us read a false outcome or a false inclusion? Every byte below could really be on the ledger: the
// hashes and signatures around it would all be genuine. Only the place where our bytes sit gives the lie away.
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
#include "../src/client.c"
#include "../src/zstd.c"
#include "../src/store.c"

static int failures;
static void check(bool ok, const char *name) { print(ok ? "ok    " : "FAIL  "); print(name); print("\n"); failures += !ok; }
static u8 buffer[1 << 20];
static writer w;
static void begin(void) { w = (writer){buffer, 0, sizeof buffer, false}; }
static reader made(void) { return r_over(buffer, w.len); }
static void words(int n, const u32 *v) { while (n--) w_u32(&w, *v++); }
#define WORDS(...) words(sizeof((u32[]){__VA_ARGS__}) / 4, (u32[]){__VA_ARGS__})

static u8 mine[32], theirs[32];
static transaction T;
static void our_result(void) { w_raw(&w, mine, 32); w_u64(&w, 5000); WORDS(-1u, 1, 0, 24, -2u, 0); }          // our call failed: it trapped
static void forged_result(void) { // creates an account whose address is our hash, then sends it 2^32 stroops
    w_raw(&w, theirs, 32); w_u64(&w, 300);
    WORDS(0, 3, 0, 0, 0, 0, 2, 0, 0, 0); w_raw(&w, mine, 32); WORDS(0, 1, 0, 0, 1, 0, 0);                    // reads as "fee 1, code 0, success"
}
static void set_start(u32 count) { WORDS(1); w_raw(&w, theirs, 32); WORDS(1, 0, 1, 0, 0, count); }           // one phase, one component, no base fee
static void call_carrying_us(u32 type) { // somebody's contract call with our whole signed transaction as a bytes argument
    WORDS(type, 0); w_raw(&w, theirs, 32); WORDS(100, 0, 1, 0, 0, 1, 0, 24, 0, 1); w_raw(&w, theirs, 32);
    w_var(&w, "f", 1); WORDS(1, 13); w_var(&w, tx_envelope(&T), tx_size(&T)); WORDS(0, 0, 0);
}
static presence included(void) { return find(made(), "W", 'T', tx_envelope(&T), tx_size(&T), null); }

ENTRY {
    (void)argc; (void)argv;
    keypair k;
    u8 seed[32] = {1}, net[32];
    tx_result r;
    keypair_from_seed(&k, seed);
    network_id(net, TESTNET.passphrase);
    tx_params p = {.seq = 7, .inclusion_fee = 100};
    copy(p.source, k.pub, 32);
    __builtin_memset(theirs, 0x77, 32);
    check(tx_pay(&T, net, &p, &k, theirs, 1), "our transaction");
    copy(mine, T.hash, 32);

    begin(); WORDS(1); our_result();
    check(read_result(made(), "*Q", mine, &r) == RESULT_OK && r.code == -1 && r.fee_charged == 5000, "our failure is read as a failure");
    begin(); WORDS(2); forged_result(); our_result();
    check(read_result(made(), "*Q", mine, &r) == RESULT_OK && r.code == -1 && r.fee_charged == 5000, "an account named after our hash does not turn it into a success");
    begin(); WORDS(1); forged_result();
    check(read_result(made(), "*Q", mine, &r) == RESULT_BAD, "and is not mistaken for our result when we have none");
    begin(); WORDS(1); w_raw(&w, theirs, 32); w_u64(&w, 700); WORDS(-13u); our_result(); WORDS(0);
    check(read_result(made(), "*Q", mine, &r) == RESULT_OK && r.code == -1, "our result is found inside someone's fee bump");
    begin(); WORDS(1); our_result(); WORDS(0);
    check(read_result(made(), "*Q", mine, &r) == RESULT_BAD, "bytes left over make results unreadable");
    begin(); WORDS(2); our_result(); w_raw(&w, theirs, 32); w_u64(&w, 1); WORDS(0, 1, 0, 99, 0, 0);
    check(read_result(made(), "*Q", mine, &r) == RESULT_BAD, "so does an unknown operation, even after ours");

    begin(); set_start(1); w_raw(&w, tx_envelope(&T), tx_size(&T));
    check(included() == PRESENT, "our transaction is found in a set");
    begin(); set_start(1); call_carrying_us(2);
    check(included() == ABSENT, "a copy of it inside another call is not");
    begin(); set_start(1); WORDS(5, 0); w_raw(&w, theirs, 32); w_u64(&w, 400); w_raw(&w, tx_envelope(&T), tx_size(&T)); WORDS(0, 0);
    check(included() == PRESENT, "it is found inside someone's fee bump");
    begin(); set_start(2); w_raw(&w, tx_envelope(&T), tx_size(&T)); call_carrying_us(9);
    check(included() == UNREADABLE, "an unknown kind of transaction makes a set unreadable, not empty");
    begin(); set_start(1); w_raw(&w, tx_envelope(&T), tx_size(&T) - 4);
    check(included() == UNREADABLE, "so does one cut short");
    begin(); for (int i = 0; i < 80000; i++) WORDS(16, 1, 1); WORDS(1);
    check(find(made(), "V", 'V', "", 0, null) == UNREADABLE, "80,000 lists inside each other are refused, not followed");
    begin(); for (int i = 0; i < 500; i++) WORDS(16, 1, 1); WORDS(1);
    check(find(made(), "V", 'V', "", 0, null) == PRESENT, "500 are fine");

    print(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
