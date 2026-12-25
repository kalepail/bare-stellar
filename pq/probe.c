// What test.py needs to see of pq.c, on the network that tests/hostcheck plays.
//   probe code                    the bytes that the client believes in: the wallet, the maker
//   probe SEED                    addresses in hex: the wallet's, the maker's, and the account's that creates the maker
//   probe SEED keys ID...         what the wallet would keep if it is told to obey its own key and these
//   probe SEED transactions       pays an account, pays a contract, takes 1 key more, takes 7, funds, creates: whole, to compare what they say with what happens
//   probe SEED PAYLOAD            what a wallet is given for this payload
#define TESTING
#include "pq.c"
#include "keyfile.c"
ENTRY {
    static transaction t; static wallet m; static request x;
    static u8 b[8192]; u8 seed[32], net[32], hash[32], ids[MANY][32];
    writer w = {.p = b, .cap = sizeof b};
    keypair owner, payer;
    if (argc == 2 && str_eq(argv[1], "code")) { print_hex(PQ, sizeof PQ); print("\n"); print_hex(MAKER, sizeof MAKER); return 0; }
    if (argc < 2 || parse_hex(seed, 32, argv[1]) != 32) return 2;
    network_id(net, "hostcheck");
    keypair_from_seed(&owner, seed); wallet_of(&m, net, key_file(argv[0], seed), null);
    if (argc == 2) { print_hex(m.at.key, 32); print(" "); print_hex(m.maker.key, 32); print(" "); print_hex(MADE_THE_MAKER.key, 32); return 0; }
    if (str_eq(argv[2], "keys")) {
        for (int i = 3; i < argc && i < 3 + MANY; i++) if (parse_hex(ids[i - 3], 32, argv[i]) != 32) return 2;
        if (!keys_of(&x, &m, ids, (u32)argc - 3)) return 1;
        print_hex(x.args.p, x.args.len);
        return 0;
    }
    if (!str_eq(argv[2], "transactions")) {
        if (parse_hex(hash, 32, argv[2]) != 32 || !w_given(&w, &m, hash)) return 1;
        print_hex(b, w.len);
        return 0;
    }
    tx_params p = {.seq = 1, .max_ledger = 1008};
    payer = owner; __builtin_memset(payer.pub, 7, 32); copy(p.source, payer.pub, 32);
    const holder me = account_of(payer.pub); holder to[2] = {{false, {0}}, {true, {0}}};
    for (int i = 0; i < 2; i++) __builtin_memset(to[i].key, 9, 32);
    for (int i = 0; i < 6; i++) {
        for (int k = 0; k < MANY; k++) __builtin_memset(ids[k], k + 1, 32);
        const bool asked = i == 5 || (i == 2 || i == 3 ? keys_of(&x, &m, ids, i == 2 ? 1 : MANY - 1) : payment_of(&x, net, &m, i == 4 ? &me : &m.at, i == 4 ? &m.at : &to[i & 1], 5));
        if (!asked || !(i == 5 ? tx_make(&t, net, &p, &payer, &m) : (i == 4 ? tx_fund : tx_ask)(&t, net, &p, &payer, &x))) return 1;
        print_hex(tx_envelope(&t), tx_size(&t)); print("\n");
    }
    return 0;
}
