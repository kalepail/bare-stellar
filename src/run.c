// What every client does once it can build a transaction: get it into a ledger, once, and prove what came of it.
//
// deliver() is the only way to send. It connects, picks the number, builds, sends, looks, and builds again if the window ended first.
// If the same request went through in the last 8 ledgers, by whoever sent it, it sends nothing. With `by`, a permission that is good
// by itself, and without a proof that it was used, it returns only when that has expired, because until then somebody else can use it.

static const network *ON = &TESTNET;
static client LINE;
enum { UNSURE = 3 };                  // what to exit with if something may have happened, or did and may have failed. Whoever called has to look before a repeat
static bool unproven;                // something is in a ledger, and what came of it is not known
static transaction TX;
typedef bool (*builder)(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what);

static _Noreturn void by_somebody_else(u64 ledger) {
    print("somebody else sent what was signed here, in ledger "); print_u64(ledger); print(". It counts once, but it may be theirs that did\n");
    stop(UNSURE, "look at the wallet before you repeat this, even if your own transaction failed");
}
#ifndef PROOF_MS
#define PROOF_MS 30000               // how long to wait for a ledger's file. Tests shorten it
#endif
static bool say(result_status s, const tx_result *r) { // whether it is known that it worked
    if (s != RESULT_OK) return false;
    print(r->code ? "failed, fee " : "succeeded, fee "); print_i64(r->fee_charged); print(" stroops\n");
    return !r->code;
}
// A ledger's file is there about 8 seconds after it closed, sometimes 25. Asks ever more rarely, some 20 times in all, and listens to
// the validators meanwhile.
static result_status outcome(client *c, const receipt *r, const u8 hash[32], tx_result *t) {
    session *from; reader m, did; u32 type; u8 before[32];
    for (const u64 began = now_ms(); ; ) {
        result_status s = fetch_ledger(ON, (u32)r->ledger, r->header_hash, &did, before);
        if (s == RESULT_OK) s = read_result(did, "*{", hash, t);
        if (s == RESULT_OK || now_ms() - began >= PROOF_MS) return s;
        for (u64 now, next = now_ms() + PROOF_MS / 100 + (now_ms() - began) / 8; (now = now_ms()) < next; ) if (!client_step(c, &from, &m, &type, next)) sys_poll(null, 0, (int)(next - now));
    }
}
// step: which one it is, for a command that sends several, or null. false if an earlier try had done it. See also unproven.
static bool deliver(const char *step, const keypair *payer, const permission *by, builder build, const void *what) {
    static bool connected;
    tx_params p = {.inclusion_fee = 10000, .by = by};
    receipt r;
    const own_tx *before;
    tx_result t; result_status known = RESULT_NOT_PUBLISHED;
    u32 ledgers = 0; bool accepted = false;                    // over all windows
    copy(p.source, payer->pub, 32);
    if (!connected && !client_open(&LINE, ON)) die("no validator would talk to us");
    connected = true;
    for (;;) {
        const char *problem = prepare(&LINE, &p);
        if (problem) die(problem);
        if (!build(&TX, LINE.seen.id, &p, payer, what)) die("could not build it");
        before = same_request(&LINE, &TX, by);
        if (LINE.elsewhere && !before) by_somebody_else(LINE.elsewhere);
        zero(&r, sizeof r);
        if (before) { r.ledger = before->ledger; r.elsewhere = LINE.elsewhere; copy(TX.hash, before->hash, 32); break; }
        // Said before it is sent: if this is cut short, it is what to look for.
        print("sending "); print_hex(TX.hash, 32); print(", good until ledger "); print_u64(p.max_ledger - 1); print("\n");
        problem = submit(&LINE, &TX, &p, &r);
        if (r.ledger) break;
        if (!r.dead) { print("it may still be included, up to ledger "); print_u64(p.max_ledger - 1); print(". Look whether it was before you repeat this\n"); stop(UNSURE, problem); }
        if (r.elsewhere) by_somebody_else(r.elsewhere);
        ledgers += r.ledgers; accepted |= r.accepted_ms != 0;
        if (ledgers >= (accepted || r.overtaken ? 3 * WINDOW : WINDOW / 2)) die(problem);
    }
    if (step) { print(step); print(": "); }
    print(!before ? "included in ledger " : by && by->one ? "only one of these counts at a time, and one was already included in ledger " : "the same was already included in ledger "); print_u64(r.ledger); print("\n");
    if (anchor(&LINE, &r)) {
        print("to check it later: pq result "); print_u64(r.ledger); print(" "); print_hex(r.header_hash, 32); print(" "); print_hex(TX.hash, 32); print("\n");
        known = outcome(&LINE, &r, TX.hash, &t);
        if (say(known, &t)) return !before;                    // a permission that was used is used up
    } else print("could not learn that ledger's hash, so what came of it cannot be proven\n");
    if (by) {
        bool saw = outlast(&LINE, by, &r);
        if (r.elsewhere) by_somebody_else(r.elsewhere);
        if (!saw) stop(UNSURE, "could not see until what was signed expired. If this failed, look at the wallet before you repeat it");
    }
    if (known == RESULT_OK) sys_exit(1);                       // it failed. Whatever was to follow needs it
    unproven = true;
    print("whether it worked is not known yet\n");
    return !before;
}

static void must(result_status s) {
    if (s == RESULT_NOT_PUBLISHED) stop(UNSURE, "not published yet, most likely");
    if (s != RESULT_OK) die("what is published does not match what consensus agreed on, or lacks this transaction");
}
// What became of a transaction, checked back to the hash that deliver() printed.
static int result(const char *ledger, const char *header, const char *hash) {
    u64 n; u8 h[32], t[32], before[32]; tx_result r; reader did;
    if (!parse_u64(&n, ledger) || n >> 32 || parse_hex(h, 32, header) != 32 || parse_hex(t, 32, hash) != 32) die("expected a ledger and two hashes of 64 hex digits");
    result_status s = fetch_ledger(ON, (u32)n, h, &did, before);
    if (s == RESULT_OK) s = read_result(did, "*{", t, &r);
    must(s);
    return !say(s, &r);
}

// Every transfer of XLM to or from an address in some ledgers, the newest first, proven. The validators know the hashes of about the last
// 10 ledgers. Older ones are reached from there, back from ledger to ledger. What is printed counts once its ledger is said to be complete.
static void print_moved(reader event, const u8 *hash, const void *what) {
    move m;
    if (!read_move(event, what, &m)) return;
    print(m.in ? "received " : "sent "); print_u64(m.amount); print(m.in ? " stroops from " : " stroops to ");
    const u32 kind = load32be(m.other + 4);
    if (kind > 1) print("?"); else print_key(kind ? STRKEY_CONTRACT : STRKEY_ACCOUNT, m.other + (kind ? 8 : 12));
    print(" in transaction "); print_hex(hash, 32); print("\n");
}
enum { REACH = 8 };
static int moved(const char *address, const char *first, const char *last) {
    mover m; reader did; receipt r = {0}; holder who; u8 net[32]; u64 from, to;
    who.is_contract = address[0] == 'C';
    if (!strkey_decode(who.key, who.is_contract ? STRKEY_CONTRACT : STRKEY_ACCOUNT, address) || !parse_u64(&from, first) || !parse_u64(&to, last) || to >> 32 || from > to) die("expected an address and two ledgers");
    network_id(net, ON->passphrase); mover_of(&m, net, &who);
    if (!client_open(&LINE, ON) || !client_sync(&LINE, now_ms() + 15000)) die("no validator would talk to us");
    r.ledger = to + REACH < LINE.seen.latest ? LINE.seen.latest - REACH : to;
    if (r.ledger - from > 200) die("that is too long ago");
    if (!anchor(&LINE, &r)) die("could not learn a ledger's hash");
    for (; r.ledger >= from; r.ledger--) {
        must(fetch_ledger(ON, (u32)r.ledger, r.header_hash, &did, r.header_hash));
        if (r.ledger > to) continue;
        if (!each_event(did, print_moved, &m)) die("that ledger has a form this program does not know");
        print("that is all of ledger "); print_u64(r.ledger); print("\n");
    }
    return 0;
}

static void load_key(keypair *k, const char *path) {
    u8 text[120], seed[32];                                    // the secret is the first line. See new_key
    i64 n = read_file(path, text, sizeof text - 1);
    text[56] = 0;
    if (n < 56 || !strkey_decode(seed, STRKEY_SEED, (char *)text)) die("that file does not hold a secret key");
    keypair_from_seed(k, seed);
    wipe(text, sizeof text); wipe(seed, sizeof seed);
}
// more: a second line, 56 characters that say what the key is for, or null.
static void new_key(keypair *k, const char *path, const char *more) {
    u8 seed[32], saved[115];
    char s[114];
    const usize n = more ? 114 : 57;
    if (!sys_random(seed, 32)) die("no randomness");
    int fd = sys_create_private(path);                         // refuses to replace an existing file
    if (fd < 0) die("cannot create that file (it may already exist)");
    strkey_encode(s, STRKEY_SEED, seed); s[56] = '\n';
    if (more) { copy(s + 57, more, 56); s[113] = '\n'; }
    bool written = put_all(fd, s, n);
    sys_close(fd);
    if (!written || read_file(path, saved, sizeof saved) != (i64)n || !equal(saved, s, n)) die("the key could not be saved, so do not use that file");
    keypair_from_seed(k, seed);
    wipe(s, sizeof s); wipe(seed, sizeof seed); wipe(saved, sizeof saved);
}
