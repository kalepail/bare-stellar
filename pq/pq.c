// The client of pq.wat, all of it that is its own. src/core.c does the rest. test.py attacks both.
//
// The wallet has no function for paying. The asset contract asks it, and it wants an ML-DSA-65 signature over exactly that call.
// Its address stands for its code and its key, because a contract that can create nothing else creates it: the first instance of
// the same code, whose salt is the hash of the code. So money can arrive before the wallet exists, and nobody can take its place.
#include "../src/core.c"

// The bytes and not the source are the wallet: its address follows from their hash.
static const u8 PQ[199] = {
    0, 97, 115, 109, 1, 0, 0, 0, 1, 31, 5, 96, 3, 126, 126, 126, 1, 126, 96, 4, 126, 126, 126, 126, 1, 126, 96, 1, 126, 1,
    126, 96, 2, 126, 126, 1, 126, 96, 0, 1, 126, 2, 43, 7, 1, 108, 1, 51, 0, 0, 1, 99, 1, 66, 0, 1, 1, 99, 1, 95, 0, 2, 1,
    108, 1, 97, 0, 3, 1, 120, 1, 55, 0, 4, 1, 120, 1, 48, 0, 3, 1, 109, 1, 49, 0, 3, 3, 3, 2, 0, 0, 7, 19, 2, 12, 95, 95, 99,
    104, 101, 99, 107, 95, 97, 117, 116, 104, 0, 7, 0, 0, 8, 10, 53, 2, 36, 0, 32, 1, 66, 2, 16, 6, 34, 2, 32, 0, 32, 1, 16,
    4, 32, 1, 66, 1, 16, 6, 32, 2, 16, 2, 16, 3, 16, 5, 16, 6, 32, 0, 16, 1, 11, 14, 0, 32, 0, 32, 1, 16, 3, 32, 1, 32, 2, 16,
    0, 11, 0, 30, 17, 99, 111, 110, 116, 114, 97, 99, 116, 101, 110, 118, 109, 101, 116, 97, 118, 48, 0, 0, 0, 0, 0, 0, 0, 30,
    0, 0, 0, 0,
};
static const holder MADE_THE_MAKER = {false, { // the account that created it, GBU3VYB3TDQXFQZGB5YGIBP4YCHDMZFWVDIY2NSNQO7UVF5DRZPK3VQI. It has no power over it
    105, 186, 224, 59, 152, 225, 114, 195, 38, 15, 112, 100, 5, 252, 192, 142, 54, 100, 182, 168, 209, 141, 54, 77, 131, 191, 74, 151, 163, 142, 94, 173}};
// Instructions, bytes and fees are declared beforehand. Measured: 3,289,635 for a payment, 181,016 to fund, 413,236 to create. What is not used of the fee
// comes back, and too few instructions make it fail, which costs the fee and moves nothing.
enum { PAY_WORK = 3350000, FUND_WORK = 250000, MAKE_WORK = 500000, FEE = 1000000 };

typedef struct { u8 seed[32], code[32], salt[32]; mldsa_key key; holder maker, at; } wallet;
static void wallet_of(wallet *m, const u8 network[32], const keypair *owner) {
    u8 a[32];
    copy(m->seed, owner->seed, 32);
    hmac256(a, owner->seed, "bare ML-DSA-65", 14, null, 0); mldsa_from_seed(&m->key, a); wipe(a, sizeof a);
    sha256(m->code, PQ, sizeof PQ); sha256(m->salt, m->key.pub, sizeof m->key.pub);
    m->maker.is_contract = m->at.is_contract = true;
    contract_id(m->maker.key, network, &MADE_THE_MAKER, m->code);
    contract_id(m->at.key, network, &m->maker, m->salt);
}

// ---- XLM: a contract with a fixed address, which has an entry for every contract that holds some ----------------------

typedef struct { const wallet *m; holder from, to; u8 xlm[32], b[128]; writer args; permission by; } payment; // by: what the owner agrees to, see permission_number
static bool payment_of(payment *x, const u8 network[32], const wallet *m, const holder *from, const holder *to, i64 stroops) {
    static u8 b[512];
    writer w = {.p = b, .cap = sizeof b};
    if (stroops <= 0 || (from->is_contract == to->is_contract && equal(from->key, to->key, 32))) return false;
    *x = (payment){.m = m, .from = *from, .to = *to};
    xlm_contract(x->xlm, network);
    x->args = (writer){.p = x->b, .cap = sizeof x->b};
    w_holder(&x->args, from); w_holder(&x->args, to); w_u32(&x->args, SCV_I128); w_u64(&x->args, 0); w_u64(&x->args, (u64)stroops);
    w_agreed(&w, &(invocation){x->xlm, "transfer", 3, &x->args});
    copy(x->by.wallet, m->at.key, 32); hmac256(x->by.request, m->seed, "bare permission", 15, b, w.len);
    return !w.bad;
}
static void touch_balance(footprint *f, tx_resources *r, const u8 xlm[32], const holder *h) {
    writer *w = footprint_add(f, true);
    if (h->is_contract) {
        w_u32(w, KEY_CONTRACT_DATA); w_contract(w, xlm);
        w_u32(w, SCV_VEC); w_u32(w, 1); w_u32(w, 2); w_u32(w, SCV_SYMBOL); w_var(w, "Balance", 7); w_holder(w, h);
        w_u32(w, PERSISTENT);
        r->write_bytes += 224;
    } else { // on disk, so reading it is charged for. Enough for 3 extra signers
        w_u32(w, KEY_ACCOUNT); w_u32(w, 0); w_raw(w, h->key, 32);
        r->write_bytes += 400; r->disk_read_bytes += 400;
    }
}

// What the wallet is given to look at, for something with this hash: a map. false: the signature, true: whoever created it, void: the key.
static bool w_given(writer *w, const wallet *m, const holder *creator, const u8 hash[32]) {
    static u8 sig[MLDSA_SIGNATURE];
    u8 msg[66] = {0, 32}, random[32];                          // the context is the hash as well
    copy(msg + 2, hash, 32); copy(msg + 34, hash, 32);
    if (!sys_random(random, 32)) return false;
    mldsa_sign(sig, &m->key, msg, sizeof msg, random); wipe(random, sizeof random);
    w_u32(w, SCV_MAP); w_u32(w, 1); w_u32(w, 3);
    w_u32(w, SCV_BOOL); w_u32(w, 0); w_u32(w, SCV_BYTES); w_var(w, sig, sizeof sig);
    w_u32(w, SCV_BOOL); w_u32(w, 1); w_holder(w, creator);
    w_u32(w, SCV_VOID); w_u32(w, SCV_BYTES); w_var(w, m->key.pub, sizeof m->key.pub);
    return mldsa_verify(sig, m->key.pub, msg, sizeof msg);     // a signature from a computer that made a mistake can give the key away
}

// ---- the transactions ------------------------------------------------------------------------------------------------

// From the wallet. The payer only sends it. What the owner signs has the wallet's address in it, a number that works once, and an end.
static bool tx_pay_from(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f;
    static u8 b[512];
    const payment *x = what; const wallet *m = x->m;
    const invocation call = {x->xlm, "transfer", 3, &x->args};
    const u64 number = permission_number(&x->by, p->max_ledger);
    const u32 last = p->max_ledger - 1;
    tx_resources r = {.instructions = PAY_WORK, .write_bytes = 72, .fee = FEE};
    u8 hash[32];
    writer s = {.p = b, .cap = sizeof b}, *w;

    footprint_begin(&f);
    w_instance_key(footprint_add(&f, false), x->xlm); w_code_key(footprint_add(&f, false), m->code); w_instance_key(footprint_add(&f, false), m->at.key);
    touch_balance(&f, &r, x->xlm, &x->from); touch_balance(&f, &r, x->xlm, &x->to);
    w = footprint_add(&f, true);                               // the network remembers the number until the permission expires
    w_u32(w, KEY_CONTRACT_DATA); w_contract(w, m->at.key); w_u32(w, SCV_NONCE_KEY); w_u64(w, number); w_u32(w, TEMPORARY);

    w_u32(&s, 10); w_raw(&s, network, 32); w_u64(&s, number); w_u32(&s, last); w_contract(&s, m->at.key); w_agreed(&s, &call);
    sha256(hash, b, s.len);

    w = tx_begin(t, network, p, r.fee, OP_INVOKE_HOST_FUNCTION);
    w_invocation(w, &call);
    w_u32(w, 1); w_u32(w, 2); w_contract(w, m->at.key); w_u64(w, number); w_u32(w, last); // one permission, of the kind that covers the address
    if (s.bad || !w_given(w, m, &m->maker, hash)) return false;
    w_agreed(w, &call);
    w_soroban_data(w, &f, &r);
    return tx_sign(t, payer);
}
// From the payer's account.
static bool tx_fund(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f;
    const payment *x = what;
    tx_resources r = {.instructions = FUND_WORK, .fee = FEE};
    footprint_begin(&f);
    w_instance_key(footprint_add(&f, false), x->xlm); touch_balance(&f, &r, x->xlm, &x->from); touch_balance(&f, &r, x->xlm, &x->to);
    return tx_invoke(t, network, p, payer, &(invocation){x->xlm, "transfer", 3, &x->args}, true, &f, r);
}
// The maker creates it for anybody who asks. Its code is there, because the maker has the same.
static bool tx_make(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f;
    const wallet *m = what;
    u8 b[128];
    writer args = {.p = b, .cap = sizeof b};
    footprint_begin(&f);
    w_code_key(footprint_add(&f, false), m->code); w_instance_key(footprint_add(&f, true), m->at.key); w_instance_key(footprint_add(&f, false), m->maker.key);
    w_holder(&args, &MADE_THE_MAKER); w_u32(&args, SCV_BYTES); w_var(&args, m->code, 32); w_u32(&args, SCV_BYTES); w_var(&args, m->salt, 32);
    return tx_invoke(t, network, p, payer, &(invocation){m->maker.key, "", 3, &args}, false, &f, (tx_resources){.instructions = MAKE_WORK, .write_bytes = 104, .fee = FEE});
}
// Once for each network and each version of the code, by MADE_THE_MAKER: the code, and then its first instance.
static bool tx_code(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    (void)what; u8 hash[32];
    return tx_upload(t, network, p, payer, PQ, sizeof PQ, hash, (tx_resources){.instructions = 1500000 + 900 * sizeof PQ, .fee = 10000000 + 600 * sizeof PQ});
}
static bool tx_maker(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f;
    const wallet *m = what;
    footprint_begin(&f);
    w_code_key(footprint_add(&f, false), m->code); w_instance_key(footprint_add(&f, true), m->maker.key);
    return tx_create_contract(t, network, p, payer, m->code, m->code, 0, &(writer){0}, &f, (tx_resources){.instructions = 1000000, .write_bytes = 104, .fee = 5000000});
}
// The code, the wallet and its XLM. days 0 brings back what was archived.
typedef struct { const wallet *m; u8 xlm[32]; u32 days; } renewal;
static bool tx_keep(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f;
    const renewal *x = what;
    tx_resources r = {0};
    footprint_begin(&f);
    w_code_key(footprint_add(&f, false), x->m->code); w_instance_key(footprint_add(&f, false), x->m->at.key); touch_balance(&f, &r, x->xlm, &x->m->at);
    return tx_renew(t, network, p, payer, &f, x->days ? x->days * 17280 - 1 : 0,
                    x->days ? (tx_resources){.fee = 10000000 + 500000 * (i64)x->days} : (tx_resources){.disk_read_bytes = 4096, .write_bytes = 4096, .fee = 10000000});
}

#ifndef TESTING
static const struct { const char *name, *takes; int words; bool owner; const char *about; } COMMANDS[] = {
    {"keygen", "KEYFILE", 1, false, "make a key, in a new file"},
    {"address", "KEYFILE", 1, false, "the account that pays the fees, and the wallet. Money can arrive before the wallet exists"},
    {"wallet", "KEYFILE", 1, true, "create it"},
    {"fund", "KEYFILE STROOPS", 2, true, "from the account to the wallet"},
    {"pay", "KEYFILE ADDRESS STROOPS", 3, true, "from the wallet to an account or a contract"},
    {"renew", "KEYFILE DAYS", 2, true, "keep the wallet for 1 to 180 days from now, or bring it back"},
    {"result", "LEDGER HEADER-HASH TX-HASH", 3, false, "prove what came of a transaction. The command that sent it said what to put here"},
    {"moved", "ADDRESS FIRST LAST", 3, false, "prove what was paid to and from an address in the ledgers of the last minutes"},
    {"maker", "KEYFILE", 1, false, "once for each network, before any wallet"},
};
static void usage(usize i) {
    const usize used = str_len(COMMANDS[i].takes) + (COMMANDS[i].owner ? 8 : 0);
    print("pq "); print(COMMANDS[i].name); print(&"        "[str_len(COMMANDS[i].name)]); print(COMMANDS[i].takes); print(COMMANDS[i].owner ? " [OWNER]" : "");
    print(&"                                 "[used]); print(COMMANDS[i].about); print("\n");
}
static int help(const char *cmd) {
    if (*cmd) { print("there is no command "); print(cmd); print("\n\n"); }
    print("pq: a wallet on Stellar's testnet that obeys one ML-DSA-65 key and stores nothing\n\n");
    for (usize i = 0; i < countof(COMMANDS); i++) { print("  "); usage(i); }
    print("\nOWNER is another key file, whose wallet it is. Then KEYFILE only sends and pays the fee.\n"
          "10,000,000 stroops are 1 XLM.\n"
          "Repeating a command within 30 seconds of its last try never does it twice. Later it is a new one.\n"
          "It ends with 0 if all worked, 1 if not, 2 if it was not understood, and 3 if that is not known: look before you repeat it.\n");
    return 2;
}
ENTRY {
    static wallet m; static payment x;
    const char *cmd = argc > 1 ? argv[1] : "";
    u8 net[32];
    u64 n = 0;
    keypair payer, owner;
    usize i = 0;
    while (i < countof(COMMANDS) && !str_eq(cmd, COMMANDS[i].name)) i++;
    if (i == countof(COMMANDS)) return help(cmd);
    const int words = 2 + COMMANDS[i].words;
    if (argc != words && !(COMMANDS[i].owner && argc == words + 1)) { print("it is "); usage(i); return 2; }
    if (str_eq(cmd, "result")) return result(argv[2], argv[3], argv[4]);
    if (str_eq(cmd, "moved")) return moved(argv[2], argv[3], argv[4]);
    if (str_eq(cmd, "keygen")) new_key(&payer, argv[2]); else load_key(&payer, argv[2]);
    if (argc > words) load_key(&owner, argv[words]); else owner = payer;
    network_id(net, ON->passphrase);
    wallet_of(&m, net, &owner);
    const holder me = account_of(payer.pub);
    if (str_eq(cmd, "keygen") || str_eq(cmd, "address")) { print("account "); print_key(STRKEY_ACCOUNT, payer.pub); }
    else if (str_eq(cmd, "wallet")) deliver(null, &payer, null, tx_make, &m);
    else if (str_eq(cmd, "maker")) {
        if (!equal(payer.pub, MADE_THE_MAKER.key, 32)) die("only the account whose address is in this program can do that");
        deliver("the code", &payer, null, tx_code, null); deliver("the maker", &payer, null, tx_maker, &m);
    } else if (str_eq(cmd, "renew")) {
        static renewal k;
        if (!parse_u64(&n, argv[3]) || !n || n > 180) die("DAYS is 1 to 180, which is as long as the network allows");
        payment_of(&x, net, &m, &me, &m.at, 1); k.m = &m; copy(k.xlm, x.xlm, 32);
        deliver("bringing it back", &payer, null, tx_keep, &k); k.days = (u32)n; deliver("extending it", &payer, null, tx_keep, &k);
    } else {
        const bool pay = words == 5;
        holder to = m.at;
        if (pay) { to.is_contract = argv[3][0] == 'C'; if (!strkey_decode(to.key, to.is_contract ? STRKEY_CONTRACT : STRKEY_ACCOUNT, argv[3])) die("that address is not valid"); }
        if (!parse_u64(&n, argv[words - 1]) || n >> 63 || !payment_of(&x, net, &m, pay ? &m.at : &me, &to, (i64)n)) die("STROOPS is a number above 0, and the wallet cannot pay itself");
        if (!deliver(null, &payer, pay ? &x.by : null, pay ? tx_pay_from : tx_fund, &x)) { print("nothing new was sent. To do it once more on purpose, wait about a minute\n"); return unproven ? UNSURE : 1; }
    }
    print("\nwallet  "); print_key(STRKEY_CONTRACT, m.at.key); print("\n");
    return unproven ? UNSURE : 0;
}
#endif
