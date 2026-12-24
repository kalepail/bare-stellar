// What test.py needs to see of pq.c, on the network that tests/hostcheck plays.
//   probe SEED                    the wallet's salt, and the account that creates the maker
//   probe SEED CREATOR PAYLOAD    what a wallet is given for this payload. CREATOR is a key in hex, with a c in front if it is a contract
//   probe SEED transactions       pays an account, pays a contract, funds, creates: whole, to compare what they say with what happens
//   probe code                    the bytes that the client believes in
#define TESTING
#include "pq.c"
ENTRY {
    static transaction t; static wallet m; static payment x;
    static u8 b[8192]; u8 seed[32], net[32], hash[32];
    writer w = {.p = b, .cap = sizeof b};
    keypair owner, payer;
    if (argc == 2 && str_eq(argv[1], "code")) { print_hex(PQ, sizeof PQ); return 0; }
    if (argc < 2 || parse_hex(seed, 32, argv[1]) != 32) return 2;
    network_id(net, "hostcheck");
    keypair_from_seed(&owner, seed); wallet_of(&m, net, &owner);
    if (argc == 2) { print_hex(m.salt, 32); print(","); print_hex(MADE_THE_MAKERS.key, 32); return 0; }
    if (argc == 4) {
        holder by = {argv[2][0] == 'c' && str_len(argv[2]) == 65, {0}};
        if (parse_hex(by.key, 32, argv[2] + by.is_contract) != 32 || parse_hex(hash, 32, argv[3]) != 32 || !w_given(&w, &m, &by, hash)) return 1;
        print_hex(b, w.len);
        return 0;
    }
    tx_params p = {.seq = 1, .max_ledger = 1008};
    payer = owner; __builtin_memset(payer.pub, 7, 32); copy(p.source, payer.pub, 32);
    const holder me = account_of(payer.pub); holder to[2] = {{false, {0}}, {true, {0}}};
    for (int i = 0; i < 2; i++) __builtin_memset(to[i].key, 9, 32);
    for (int i = 0; i < 4; i++) {
        const bool built = i == 3 ? tx_make(&t, net, &p, &payer, &m) : payment_of(&x, net, &m, i == 2 ? &me : &m.at, i == 2 ? &m.at : &to[i], 5) && (i == 2 ? tx_fund : tx_pay_from)(&t, net, &p, &payer, &x);
        if (!built) return 1;
        print_hex(tx_envelope(&t), tx_size(&t)); print("\n");
    }
    return 0;
}
