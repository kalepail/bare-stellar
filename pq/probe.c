// What test.py needs to see of pq.c, on the network that tests/hostcheck plays.
//   probe code                    the bytes that the client believes in: the wallet, the maker
//   probe SEED                    addresses in hex: the wallet's, the maker's, and the account's that creates the maker
//   probe SEED keys ID...         what the wallet would keep if it is told to obey its own key and these
//   probe SEED transactions       all that this client can send, whole, to compare what they say with what happens. Then the same again, bringing back what is archived.
//                                 The order is that of test.py's host()
//   probe SEED token              the address of the wallet's own token, and what its constructor gets, in hex
//   probe SEED PAYLOAD            what a wallet is given for this payload
#define TESTING
#include "pq.c"
#include "keyfile.c"
ENTRY {
    static transaction t; static wallet m; static request x; static token xlm, own, asset[2];
    static u8 b[8192]; u8 seed[32], net[32], hash[32], ids[MANY][32];
    writer w = {.p = b, .cap = sizeof b};
    keypair owner, payer;
    if (argc == 2 && str_eq(argv[1], "code")) { print_hex(PQ, sizeof PQ); print("\n"); print_hex(MAKER, sizeof MAKER); return 0; }
    if (argc < 2 || parse_hex(seed, 32, argv[1]) != 32) return 2;
    network_id(net, "hostcheck");
    keypair_from_seed(&owner, seed); wallet_of(&m, net, key_file(argv[0], seed), null);
    if (argc == 2) { print_hex(m.at.key, 32); print(" "); print_hex(m.maker.key, 32); print(" "); print_hex(MADE_THE_MAKER.key, 32); return 0; }
    token_xlm(&xlm, net); token_own(&own, net, &m);
    if (str_eq(argv[2], "token")) { print_hex(own.at.key, 32); print(" "); print_hex(own.made, sizeof own.made); return 0; }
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
    for (int i = 0; i < 2; i++) { char text[128] = "TEST:"; usize n = 5; if (i) { copy(text, "TESTTOKEN:", 10); n = 10; } strkey_encode(text + n, STRKEY_ACCOUNT, payer.pub); if (!token_of(&asset[i], net, &m, text)) return 1; }
    for (int k = 0; k < MANY; k++) __builtin_memset(ids[k], k + 1, 32);
    enum { PAY, KEYS, FUND, WALLET, TOKENS, MINT };
    static const u64 NUMBER = 1ull << 63;
    const struct { int what; const token *of; const holder *to; const u64 *number; } all[] = {
        {PAY, &xlm, &to[0]}, {PAY, &xlm, &to[1]}, {KEYS, null, null}, {KEYS, &xlm, null}, {FUND, &xlm, &m.at}, {WALLET, null, null},
        {PAY, &asset[0], &to[0]}, {PAY, &asset[1], &to[0]}, {PAY, &asset[0], &to[1]}, {PAY, &asset[0], &me},
        {TOKENS, null, null}, {MINT, &own, null}, {PAY, &own, &to[0]}, {PAY, &own, &to[1]},
        {PAY, &xlm, &to[0], &NUMBER}, {PAY, &xlm, &to[1], &NUMBER}, {PAY, &own, &to[0], &NUMBER}, {PAY, &own, &to[1], &NUMBER}};
    for (usize j = 0; j < 2 * countof(all); j++) {
        const usize i = j % countof(all); const int what = all[i].what;
        p.restore = j >= countof(all);
        if (what == TOKENS) x = (request){.m = &m, .what = own};
        else if (what == KEYS ? !keys_of(&x, &m, ids, all[i].of ? MANY - 1 : 1) : what == MINT ? !mint_of(&x, &own, &m, 5) : what != WALLET && !payment_of(&x, all[i].of, &m, what == FUND ? &me : &m.at, all[i].to, all[i].number, 5)) return 1;
        if (!(what == WALLET ? tx_make(&t, net, &p, &payer, &m) : (what == TOKENS ? tx_token : what == FUND ? tx_fund : tx_ask)(&t, net, &p, &payer, &x))) return 1;
        print_hex(tx_envelope(&t), tx_size(&t)); print("\n");
    }
    return 0;
}
