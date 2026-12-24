#include "base.h"
#include "sys.c"
#include "sha2.c"
#include "curve25519.c"
#include "xdr.c"
#include "strkey.c"
#include "walk.c"
#include "tx.c"
#include "net.c"
#include "overlay.c"
#include "consensus.c"
#include "client.c"
#include "lang.c"
#include "contract.c"
#include "mldsa.c"
#include "slhdsa.c"
#include "pq.c"
#include "pay.c"
#include "value.c"
#include "inflate.c"
#include "archive.c"

static client C;
static transaction T;
static program P;

static void connect_all(void) {
    u64 t = now_ms();
    int n = client_open(&C, &TESTNET);
    for (u32 i = 0; i < TESTNET.count; i++) if (C.peer[i].error) {
        print("  "); print(TESTNET.v[i].host); print(": "); print(C.peer[i].error);
        if (C.peer[i].peer_said[0]) { print(" (\""); print(C.peer[i].peer_said); print("\")"); }
        print("\n");
    }
    if (!n) die("no validator would talk to us");
    print("connected to "); print_u64((u64)n); print(" of "); print_u64(TESTNET.count); print(" validators in "); print_u64(now_ms() - t); print(" ms\n");
}
// Connects if needed, then stamps the transaction about to be built with a sequence number and its last ledger.
static i64 GIVEN;                              // the sequence number from seq=N, or 0
static bool SEVERAL; // the command sends several transactions and picks its own numbers
static void ready(tx_params *p) {
    static bool connected;
    if (!connected) { connect_all(); connected = true; }
    const char *problem = prepare(&C, p);
    if (problem) die(problem);
    // A number far ahead of the ledger would lock the account until the ledger gets there, so a typing error must not.
    if (GIVEN > p->seq + ((i64)WINDOW << 32)) die("that sequence number is ahead of the ledger, so it cannot be one that was printed here");
    if (GIVEN) p->seq = GIVEN;
}
static int watch(u64 count) {
    connect_all();
    client_sync(&C, now_ms() + 15000);
    for (u64 slot = C.seen.latest; count; count--, slot++) {
        reader set;
        if (!wait_final(&C, slot, now_ms() + 30000)) die("lost sight of consensus");
        ledger_value v = *final_value(&C, slot);
        print("ledger "); print_u64(slot); print("  closed "); print_u64(v.close_time); print("  set "); print_hex(v.tx_set, 8);
        if (v.empty) print("  (agreed empty)");
        else if (fetch_set(&C, &v, &set, now_ms() + 20000)) { print("  "); print_u64(r_left(&set)); print(" bytes, hash checked"); }
        print("\n");
    }
    client_close(&C);
    return 0;
}

// Waits for somebody to create this account.
static int await(const u8 key[32]) {
    u8 pattern[40] = {0};                      // operation CREATE_ACCOUNT, key type Ed25519, key
    copy(pattern + 8, key, 32);
    connect_all();
    client_sync(&C, now_ms() + 15000);
    for (u64 slot = C.seen.latest, n = 0; n < 60; n++, slot++) {
        reader set;
        if (!wait_final(&C, slot, now_ms() + 30000)) die("lost sight of consensus");
        ledger_value v = *final_value(&C, slot);
        if (v.empty) continue;
        if (!fetch_set(&C, &v, &set, now_ms() + 20000)) die("could not fetch a transaction set");
        if (find(set, "W", 'O', pattern, 40, null) == PRESENT) {
            print("a transaction creating it is in ledger "); print_u64(slot); print("\n");
            client_close(&C);
            return 0;
        }
    }
    die("nobody created that account in the last 60 ledgers");
}
static void load_key(keypair *k, const char *path) {
    u8 text[80], seed[32];
    i64 n = read_file(path, text, sizeof text - 1);
    if (n < 56) die("cannot read that key file");
    text[56] = 0;
    if (!strkey_decode(seed, STRKEY_SEED, (char *)text)) die("the key file does not hold a valid secret key");
    keypair_from_seed(k, seed);
    wipe(text, sizeof text); wipe(seed, sizeof seed);
}
static int keygen(const char *path) {
    u8 seed[32];
    keypair k;
    char s[57];
    if (!sys_random(seed, 32)) die("no randomness");
    int fd = sys_create_private(path); // refuses to replace an existing file
    if (fd < 0) die("cannot create that file (it may already exist)");
    strkey_encode(s, STRKEY_SEED, seed);
    u8 saved[58];
    bool written = put_all(fd, s, 56) && put_all(fd, "\n", 1);
    sys_close(fd);
    if (!written || read_file(path, saved, sizeof saved) != 57 || !equal(saved, s, 56)) die("the key could not be saved, so do not use that file");
    wipe(saved, sizeof saved);
    keypair_from_seed(&k, seed);
    print_key(STRKEY_ACCOUNT, k.pub); print("\n");
    wipe(s, sizeof s); wipe(seed, sizeof seed);
    return 0;
}
static u64 number(const char *s, const char *what) { u64 v; if (!parse_u64(&v, s)) die(what); return v; }
static u32 number32(const char *s, const char *what) { u64 v = number(s, what); if (v > 0xffffffff) die(what); return (u32)v; }
static void address(u8 key[32], u8 version, const char *s) { if (!strkey_decode(key, version, s)) die("that address is not valid"); }
static void hash_arg(u8 out[32], const char *s) { if (parse_hex(out, 32, s) != 32) die("expected 64 hex digits"); }

static void say_how_to_check(receipt *r, const u8 hash[32]) {
    if (!anchor(&C, r)) { print("could not learn that ledger's header hash, so its outcome cannot be proven\n"); return; }
    print("check the outcome with: bare result "); print_u64(r->ledger); print(" "); print_hex(r->header_hash, 32); print(" "); print_hex(hash, 32); print("\n");
}
// What a wallet signed was delivered by somebody else too, or instead. It counts once, but only one of the two succeeded.
static void by_somebody_else(u64 ledger) {
    print("somebody else sent what this wallet signed, or something with the same number, in ledger "); print_u64(ledger); print(". It can only count once, but it may be theirs that did\n");
    die("look at the wallet before you repeat this, even if your own transaction failed");
}
// Sends T. False when its window ended first: then nothing can come of it any more, and the caller builds it again for
// the next window. If the same request already went through in the last few ledgers, that one is reported instead.
static bool sent(const tx_params *p, receipt *r, bool *earlier) {
    static u32 ledgers; static bool accepted;  // across the windows of one request
    const own_tx *o = GIVEN ? null : same_request(&C, &T, p->by);
    for (int i = 0; GIVEN && i < C.owns; i++) if (C.own[i].seq == GIVEN) o = &C.own[i];
    if (C.elsewhere && !o) by_somebody_else(C.elsewhere);
    if (o) {
        zero(r, sizeof *r);
        r->ledger = o->ledger; r->seq = o->seq; r->elsewhere = C.elsewhere;
        copy(T.hash, o->hash, 32);
        print(GIVEN ? "that sequence number was already used in ledger " : "the same request was already included in ledger "); print_u64(o->ledger);
        print(", as "); print_hex(o->hash, 32); print("\n");
        *earlier = true;
        return true;
    }
    print("transaction "); print_hex(T.hash, 32); print("  "); print_u64(tx_size(&T)); print(" bytes, sequence "); print_i64(p->seq); print("\n");
    const char *problem = submit(&C, &T, p, r);
    if (r->accepted_ms) { print("  accepted by a validator after "); print_u64(r->accepted_ms); print(" ms"); if (r->sends > 1) { print(", sent "); print_u64(r->sends); print(" times"); } print("\n"); }
    if (r->ledger) {
        print("  included in ledger "); print_u64(r->ledger); print(" after "); print_u64(r->included_ms); print(" ms\n");
        r->seq = p->seq;
        ledgers = 0; accepted = *earlier = false;
        return true;
    }
    if (!r->dead) {
        print("  it may still be included");
        if (SEVERAL || p->by) { print(", up to ledger "); print_u64(p->max_ledger - 1); print(". Look whether it was before you repeat the command\n"); }
        else { print(". To try again without doing it twice, add: seq="); print_i64(p->seq); print("\n"); }
        die(problem);
    }
    ledgers += r->ledgers; accepted |= r->accepted_ms != 0;
    if (r->elsewhere) by_somebody_else(r->elsewhere);
    if (r->overtaken && !GIVEN && ledgers < 3 * WINDOW) { print("  another transaction of this account came first, so it gets the next number\n"); return false; }
    if (ledgers >= (accepted ? 3 * WINDOW : WINDOW / 2)) { print("  it was not included and never will be\n"); if (GIVEN && !accepted && !r->overtaken) print("  perhaps that sequence number was used before, and then the first try went through\n"); die(problem); }
    print("  its window ended first, so it goes into the next one\n");
    return false;
}
static int finish(const tx_params *p, receipt *r, bool earlier) {
    say_how_to_check(r, T.hash);
    if (p->by) {
        print("what the wallet signed is good until ledger "); print_u64(window_end(r->ledger) - 1); print(". Looking whether somebody else uses it...\n");
        bool saw = outlast(&C, p->by, r);
        if (r->elsewhere) by_somebody_else(r->elsewhere);
        if (!saw) die("could not see all of that time. If the transaction failed, look at the wallet before you repeat it: somebody else may have used what it signed");
        print("nobody did\n");
    }
    client_close(&C);
    if (!earlier) return 0;
    print("nothing new was sent");
    if (p->by) print(". To do it once more on purpose, wait about a minute");
    else if (!GIVEN) { print(". To do it once more on purpose, add: seq="); print_i64(p->seq); }
    print("\n");
    return 1;
}
static void compile_file(const char *path) {
    static char source[262144];
    i64 n = read_file(path, (u8 *)source, sizeof source);
    if (n < 0) die("cannot read the source file");
    if (!compile(&P, source, (usize)n)) { print(path); print(":"); print_u64(P.line); print(": "); die(P.error); }
}
// Uploads a contract's code. Its sequence number, in the receipt, goes into the address of the contract made from it: a new
// one every time, and still the same when a command that was cut short is repeated.
static void upload(const u8 net[32], tx_params *p, const keypair *k, const u8 *wasm, u32 size, u8 hash[32], receipt *r) {
    u8 code[32];
    bool earlier;
    do {
        ready(p);
        if (!tx_upload(&T, net, p, k, wasm, size, code, (tx_resources){.instructions = 1500000 + 900 * size, .fee = 10000000 + 600 * (i64)size})) die("could not build it");
        print("upload: ");
    } while (!sent(p, r, &earlier));
    copy(hash, T.hash, 32);
}
// WALLET on the command line: pq or hash, and then :KEYFILE if it is not the sender's.
static void which(wallet *m, const u8 net[32], const keypair *k, const char *s) {
    keypair other;
    bool pq = str_starts(s, "pq");
    const char *file = s + (pq ? 2 : 4);
    if ((!pq && !str_starts(s, "hash")) || (*file && *file != ':')) die("the kinds of wallet are pq and hash");
    if (*file) { load_key(&other, file + 1); k = &other; }
    wallet_of(m, net, pq ? PQ_WALLET : HASH_WALLET, k);
}
// The transaction will carry a permission that is good by itself, so that is what may only happen once.
static void lend(tx_params *p, permission *by, const wallet *m, const invocation *call, u32 calls) {
    if (GIVEN) die("seq=N does not work with a wallet, because somebody else can send what it signs. Repeating a command within 30 seconds of its last try is safe");
    permission_of(by, m, call, calls);
    p->by = by;
}
static int make(const u8 net[32], tx_params *p, const keypair *k, const wallet *m) {
    u8 first[32];
    receipt up, made;
    bool earlier;
    upload(net, p, k, m->wasm, (u32)m->size, first, &up);
    do { ready(p); if (!tx_make_wallet(&T, net, p, k, m)) die("could not build it"); print("create: "); } while (!sent(p, &made, &earlier));
    say_how_to_check(&up, first);
    say_how_to_check(&made, T.hash);
    print("wallet "); print_key(STRKEY_CONTRACT, m->at.key); print("  (once both of those show success)\n");
    client_close(&C);
    return 0;
}
// Keeps entries alive for so many days from now, after bringing back those that were archived.
static int renew(const u8 net[32], tx_params *p, const keypair *k, const footprint *f, u64 days) {
    u8 hash[2][32];
    receipt r[2];
    bool earlier;
    if (!days || days > 180) die("DAYS is 1 to 180, which is as long as the network allows");
    for (int i = 0; i < 2; i++) {
        do {
            ready(p);
            if (!tx_renew(&T, net, p, k, f, i ? (u32)days * 17280 - 1 : 0, i ? (tx_resources){.fee = 10000000 + 500000 * (i64)days} : (tx_resources){.disk_read_bytes = 4096, .write_bytes = 4096, .fee = 10000000})) die("could not build it");
            print(i ? "extend: " : "restore: ");
        } while (!sent(p, &r[i], &earlier));
        copy(hash[i], T.hash, 32);
    }
    for (int i = 0; i < 2; i++) say_how_to_check(&r[i], hash[i]);
    client_close(&C);
    return 0;
}
// Source to running contract over one connection: compile, upload, create. Repeated, it carries on where it stopped.
static int launch(const u8 net[32], tx_params *p, const keypair *k, const char *path, int argc, char **argv) {
    u8 id[32], upload_hash[32];
    compile_file(path);
    const char *problem = contract_create(&T, net, p, k, &P, 0, id, argc, argv); // a trial run, so a wrong argument costs nothing
    if (problem) die(problem);
    print("compiled to "); print_u64(P.size); print(" bytes\n");
    receipt up, made;
    bool earlier;
    upload(net, p, k, P.wasm, (u32)P.size, upload_hash, &up);
    do {
        ready(p);
        if ((problem = contract_create(&T, net, p, k, &P, up.seq, id, argc, argv))) die(problem);
        print("create: ");
    } while (!sent(p, &made, &earlier));
    say_how_to_check(&up, upload_hash);
    say_how_to_check(&made, T.hash);
    print("contract "); print_key(STRKEY_CONTRACT, id); print("  (once both of those show success)\n");
    client_close(&C);
    return 0;
}
static int result(u32 ledger, const u8 header[32], const u8 tx[32], const writer *expected) {
    tx_result r;
    switch (fetch_result(&TESTNET, ledger, header, tx, &r)) {
        case RESULT_NOT_PUBLISHED: die("could not get that ledger from the archive; most likely it is not published yet, which happens every 64 ledgers");
        case RESULT_BAD: die("the archive's data does not match what consensus agreed on, or lacks this transaction");
        case RESULT_OK: break;
    }
    print(r.code == 0 ? "succeeded" : "failed"); print(", fee charged "); print_i64(r.fee_charged); print(" stroops, code "); print_i64(r.code);
    if (r.code) { print(", operation code "); print_i64(r.op_code); }
    if (r.code == 0 && r.op_type == OP_INVOKE_HOST_FUNCTION) {
        print("\nreturn value and events hash to "); print_hex(r.success_hash, 32);
        print("\nreturned ");
        if (expected) { // that value and no events
            u8 h[32];
            w_u32((writer *)expected, 0);
            sha256(h, expected->p, expected->len);
            bool same = equal(h, r.success_hash, 32);
            print(same ? "exactly the value you gave\n" : "something else than the value you gave, or it also reported events\n");
            return !same;
        }
        if (!guess_return(r.success_hash)) print("something with events, or too large to find by trying values");
    }
    if (expected) print(", so there is no value to compare");
    print("\n");
    return r.code != 0 || expected;
}

static const char USAGE[] =
    "bare: Stellar testnet from raw bytes. Talks to validators directly.\n\n"
    "  bare keygen  KEYFILE\n"
    "  bare address KEYFILE [WALLET]                             whose key that is, or where its wallet is or will be\n"
    "  bare await   G-ADDRESS                                    wait for an account to be created\n"
    "  bare create  KEYFILE G-ADDRESS STROOPS\n"
    "  bare pay     KEYFILE ADDRESS STROOPS [WALLET]             to an account or a contract, from the account or from that wallet\n"
    "  bare wallet  KEYFILE [WALLET]                             create a wallet for this key, a contract that obeys only the key.\n"
    "                                                            Money can arrive before that\n"
    "  bare renew   KEYFILE DAYS [WALLET]                        keep that wallet alive for 1 to 180 days from now, or bring it\n"
    "                                                            back: contracts are archived when their rent runs out\n"
    "  bare launch  KEYFILE SOURCE.cable [INIT-ARGS...]          compile, upload and create a contract\n"
    "  bare call    KEYFILE C-ADDRESS SOURCE.cable FUNCTION [ARGS...]\n"
    "  bare result  LEDGER HEADER-HASH TX-HASH [VALUE]           prove what happened, and that a call returned VALUE\n"
    "  bare watch   [LEDGERS]                                    follow consensus\n\n"
    "WALLET is one of these, and every key has both. Without it, wallet and renew take pq:\n"
    "  pq       safe from quantum computers: ML-DSA              hash     the same, in case ML-DSA is ever broken: SLH-DSA\n"
    "With pq:OTHER-KEYFILE or hash:OTHER-KEYFILE, that key's wallet agrees, and KEYFILE only sends and pays the fee.\n\n"
    "Repeating a command within 30 seconds of its last try never does it twice. Every command that sends prints its sequence number, and\n"
    "adding seq=N at the end uses that number again: however often and however much later, at most one of them counts.\n"
    "What a wallet signs can be sent by anybody who sees it, for up to 40 seconds. It counts once. bare waits until\n"
    "that is over, and says so if somebody else did. seq=N does not work there.\n\n"
    "Exit status 0 from a command that sends something means it was included, not that it succeeded: check with result.\n\n"
    "For any contract, whatever made it:\n"
    "  bare upload  KEYFILE WASM-FILE\n"
    "  bare deploy  KEYFILE WASM-HASH SALT-HEX|- [TOUCHES...] [VALUES...]\n"
    "  bare invoke  KEYFILE C-ADDRESS|xlm WASM-HASH|- FUNCTION [TOUCHES...] [VALUES...]\n"
    "  bare renew   KEYFILE DAYS C-ADDRESS WASM-HASH|- [TOUCHES...]\n"
    "values:  7  i128:7  true  false  void  sym:name  hex:00ff  file:PATH  G-ADDRESS  C-ADDRESS  me  xlm  [a,b,c]\n"
    "touches: write (its instance)  +data:KEY  +xlm  +balance:ADDRESS  +allowance:OWNER:SPENDER\n"
    "         +contract:C-ADDRESS:WASM-HASH (another contract, and each +data after it is one of its entries)\n"
    "         +code:WASM-HASH (other code, for a contract that turns into it)\n"
    "         sign (the sender agrees to this call)  sign:WALLET (that wallet does)  work=MILLIONS (of instructions)\n"
    "At the end, for each further call to agree to, made inside this one:  -- C-ADDRESS|xlm FUNCTION [VALUES...]\n";

ENTRY {
    const char *cmd = argc > 1 ? argv[1] : "";
    if (str_eq(cmd, "watch")) return watch(argc > 2 ? number(argv[2], "how many ledgers?") : 5);
    if (str_eq(cmd, "keygen") && argc == 3) return keygen(argv[2]);
    if (str_eq(cmd, "await") && argc == 3) { u8 key[32]; address(key, STRKEY_ACCOUNT, argv[2]); return await(key); }
    if (str_eq(cmd, "result") && (argc == 5 || argc == 6)) {
        u8 header[32], tx[32], none[32];
        static u8 b[65536];
        writer value = {.p = b, .cap = sizeof b - 4};
        zero(none, 32);
        if (argc == 6 && !w_one_value(&value, argv[5], none, none)) die("that is not a value");
        value.cap = sizeof b;
        hash_arg(header, argv[3]); hash_arg(tx, argv[4]);
        return result(number32(argv[2], "which ledger?"), header, tx, argc == 6 ? &value : null);
    }
    if (argc >= 3 && str_eq(cmd, "address")) {
        keypair k;
        load_key(&k, argv[2]);
        if (argc > 3) { static wallet m; u8 net[32]; network_id(net, TESTNET.passphrase); which(&m, net, &k, argv[3]); print_key(STRKEY_CONTRACT, m.at.key); }
        else print_key(STRKEY_ACCOUNT, k.pub);
        print("\n");
        return 0;
    }
    if (argc < (str_eq(cmd, "wallet") ? 3 : 4) || (argc == 4 && str_starts(argv[3], "seq="))) { print(USAGE); return 2; }

    keypair k;
    u8 net[32], a[32], b[32], id[32];
    network_id(net, TESTNET.passphrase);
    load_key(&k, argv[2]);
    tx_params p = {.inclusion_fee = 10000};
    copy(p.source, k.pub, 32);
    receipt r;
    bool earlier;
    SEVERAL = str_eq(cmd, "launch") || str_eq(cmd, "wallet") || str_eq(cmd, "renew");
    if (str_starts(argv[argc - 1], "seq=")) {
        if (SEVERAL) die("this sends several transactions and picks its own numbers");
        GIVEN = (i64)number(argv[--argc] + 4, "seq=N takes a number");
        if (GIVEN <= 0) die("seq=N takes a number from 1 to 9223372036854775807");
    }

    if (str_eq(cmd, "launch")) return launch(net, &p, &k, argv[3], argc - 4, argv + 4);
    if (str_eq(cmd, "call") && argc >= 6) {
        address(id, STRKEY_CONTRACT, argv[3]);
        compile_file(argv[4]);
        const char *problem = contract_call(&T, net, &p, &k, &P, id, argv[5], argc - 6, argv + 6); // a trial run, so a wrong argument is caught before connecting
        if (problem) die(problem);
        do { ready(&p); if ((problem = contract_call(&T, net, &p, &k, &P, id, argv[5], argc - 6, argv + 6))) die(problem); } while (!sent(&p, &r, &earlier));
        return finish(&p, &r, earlier);
    }
    static wallet m;
    if (str_eq(cmd, "wallet") && argc <= 4) { which(&m, net, &k, argc == 4 ? argv[3] : "pq"); return make(net, &p, &k, &m); }
    if (str_eq(cmd, "renew") && argc <= 5) {
        static footprint f;
        which(&m, net, &k, argc == 5 ? argv[4] : "pq");
        wallet_entries(&f, net, &m);
        return renew(net, &p, &k, &f, number(argv[3], "DAYS must be a number"));
    }
    static permission by;
    if (str_eq(cmd, "pay") && (argc == 5 || argc == 6)) {
        static transfer x;
        holder to;
        if (!parse_holder(&to, argv[3])) die("that address is not valid");
        if (argc == 6) which(&m, net, &k, argv[5]);
        i64 amount = (i64)number(argv[4], "STROOPS must be a number");
        if (argc == 6 && transfer_begin(&x, net, &m.at, &to, amount)) lend(&p, &by, &m, &(invocation){x.xlm.key, "transfer", 3, &x.args}, 1);
        do {
            ready(&p);
            if (!(argc == 6 ? tx_pay_from(&T, net, &p, &k, &m, &to, amount) : to.is_contract ? tx_pay_contract(&T, net, &p, &k, &to, amount) : tx_pay(&T, net, &p, &k, to.key, amount))) die("could not build it");
        } while (!sent(&p, &r, &earlier));
        return finish(&p, &r, earlier);
    }
    if (str_eq(cmd, "create") && argc == 5) {
        address(a, STRKEY_ACCOUNT, argv[3]);
        i64 amount = (i64)number(argv[4], "STROOPS must be a number");
        do { ready(&p); if (!tx_create_account(&T, net, &p, &k, a, amount)) die("could not build it"); } while (!sent(&p, &r, &earlier));
        return finish(&p, &r, earlier);
    }
    // Generous fees on purpose: rent depends on live network state, and whatever is not used comes back.
    if (str_eq(cmd, "upload") && argc == 4) {
        static u8 wasm[131072];
        i64 n = read_file(argv[3], wasm, sizeof wasm);
        if (n <= 0) die("cannot read that wasm file (the limit is 128 KiB)");
        do { ready(&p); if (!tx_upload(&T, net, &p, &k, wasm, (usize)n, a, (tx_resources){.instructions = 1500000 + 900 * (u32)n, .fee = 10000000 + 600 * n})) die("could not build it"); } while (!sent(&p, &r, &earlier));
        print("wasm hash "); print_hex(a, 32); print("\n");
        return finish(&p, &r, earlier);
    }
    static raw_call c;
    u8 xlm[32];
    xlm_contract(xlm, net);
    if (str_eq(cmd, "deploy") && argc >= 5) {
        hash_arg(a, argv[3]);
        if (str_eq(argv[4], "-")) copy(b, a, 32); else hash_arg(b, argv[4]); // -: the code's own hash, so other code gets another address
        holder me = account_of(p.source);
        contract_id(id, net, &me, b);
        const char *problem = parse_raw(&c, id, a, true, argc - 5, argv + 5, k.pub, xlm);
        if (problem) die(problem);
        do { ready(&p); if (!tx_create_contract(&T, net, &p, &k, a, b, c.call[0].argc, c.args, &c.f, c.r)) die("could not build it"); } while (!sent(&p, &r, &earlier));
        print("contract "); print_key(STRKEY_CONTRACT, id); print("\n");
        return finish(&p, &r, earlier);
    }
    if (str_eq(cmd, "renew") && argc >= 6) {
        address(id, STRKEY_CONTRACT, argv[4]);
        if (!str_eq(argv[5], "-")) hash_arg(a, argv[5]);
        const char *problem = parse_raw(&c, id, str_eq(argv[5], "-") ? null : a, false, argc - 6, argv + 6, k.pub, xlm);
        if (problem) die(problem);
        return renew(net, &p, &k, &c.f, number(argv[3], "DAYS must be a number"));
    }
    if (str_eq(cmd, "invoke") && argc >= 6) {
        bool built_in = str_eq(argv[4], "-");
        if (str_eq(argv[3], "xlm")) copy(id, xlm, 32); else address(id, STRKEY_CONTRACT, argv[3]);
        if (!built_in) hash_arg(a, argv[4]);
        const char *problem = parse_raw(&c, id, built_in ? null : a, false, argc - 6, argv + 6, k.pub, xlm);
        if (problem) die(problem);
        c.call[0].function = argv[5];
        if (c.from) { which(&m, net, &k, c.from); lend(&p, &by, &m, c.call, c.calls); }
        do {
            ready(&p);
            if (!(c.from ? tx_invoke_from(&T, net, &p, &k, &m, c.call, c.calls, &c.f, c.r) : tx_invoke(&T, net, &p, &k, c.call, c.calls, c.sign, &c.f, c.r))) die("could not build it");
        } while (!sent(&p, &r, &earlier));
        return finish(&p, &r, earlier);
    }
    print(USAGE);
    return 2;
}
