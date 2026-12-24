// Signs for the post-quantum wallets, for tests/hostcheck.
//   pqsign KIND SEED                     prints the wallet's salt, and the key of the account that created the makers
//   pqsign KIND SEED [ACCOUNT] PAYLOAD   prints what the wallet is given, as a contract value. ACCOUNT, a key in hex, created
//                                        the wallet, not the maker: for contracts that no maker exists for
#include "../src/base.h"
#include "../src/sys.c"
#include "../src/sha2.c"
#include "../src/curve25519.c"
#include "../src/xdr.c"
#include "../src/strkey.c"
#include "../src/tx.c"
#include "../src/mldsa.c"
#include "../src/slhdsa.c"
#include "../src/pq.c"
#include "../src/pay.c"

ENTRY {
    static wallet m;
    static pq_key q;
    static u8 b[16384];
    writer w = {.p = b, .cap = sizeof b};
    u8 seed[32], payload[32], net[32];
    keypair k;
    if (argc < 3 || parse_hex(seed, 32, argv[2]) != 32) return 2;
    keypair_from_seed(&k, seed);
    network_id(net, "hostcheck");
    wallet_of(&m, net, str_eq(argv[1], "hash") ? HASH_WALLET : PQ_WALLET, &k);
    if (argc == 3) { print_hex(m.salt, 32); print(","); print_hex(MADE_THE_MAKERS.key, 32); print("\n"); return 0; }
    q = *m.q;
    if (argc == 5) { q.by.is_contract = false; if (parse_hex(q.by.key, 32, argv[3]) != 32) return 2; }
    if (parse_hex(payload, 32, argv[argc - 1]) != 32 || !w_given(&w, &q, payload)) return 1;
    print_hex(b, w.len); print("\n");
    return 0;
}
