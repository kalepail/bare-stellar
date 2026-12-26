// The real client against validators and a store that lie. Every scenario forks three fake validators onto this machine
// and runs the client in the parent. macOS only: it borrows a few functions from libSystem that the project never uses.
#define LOST_MS 4000
#define PROOF_MS 600
#define PATIENCE_MS 200
#define LIVE_MS live_ms
static int live_ms = 1000;                // the ledgers here come faster than that, so only a scenario that shortens it can tell
#define TESTING
#include "../pq/pq.c"
#include "../pq/keyfile.c"
extern int bind(int, const void *, u32), listen(int, int), accept(int, void *, void *), fork(void), usleep(u32), kill(int, int), waitpid(int, int *, int);

static bool tcp_recv(int fd, void *data, usize n, u64 deadline) {
    u8 *p = data;
    while (n) {
        i64 k = tcp_recv_some(fd, p, n, deadline);
        if (k <= 0) return false;
        p += k;
        n -= (usize)k;
    }
    return true;
}
#define WORDS(w, ...) do { const u32 v_[] = {__VA_ARGS__}; for (usize i_ = 0; i_ < countof(v_); i_++) w_u32(w, v_[i_]); } while (0)
enum { FIRST = 6402724, PAST = FIRST - 12, AT = FIRST + 2, LAST = FIRST + 3, CLOSE_MS = 200, CLOSE_SECONDS = 5 }; // a ledger every 200 ms that claims to take 5 s. LAST ends a window of 8
static network NET = {"a network of liars", "127.0.0.1", "/", 0, 0, 2, 3, {{0}}};
static keypair VK[3];
extern void *mmap(void *, usize, int, int, int, i64); extern int pipe(int *), dup2(int, int);
static u8 netid[32], theirs[32];
static u64 t0, start;                    // close time of FIRST, and when it happens here
typedef struct { usize n; u8 b[8192]; } sent;
static sent got[4];                      // the client's transactions, once a validator has them: the last one made for each window
static int window_of(const u8 *envelope) { return (int)((load32be(envelope + 68) - LAST - 1) / WINDOW); }
static int turn(u64 slot) { return slot >= AT && slot < AT + 4 * WINDOW && (slot - AT) % WINDOW == 0 ? (int)((slot - AT) / WINDOW) : -1; } // whose this ledger is, or -1

typedef struct {
    const char *name, *validators;       // one letter each, see serve()
    enum { NOTHING, INCLUDE, CARRY } set; // what ledger AT holds, and the same place in later windows
    bool then_empty, then_different;     // the ledger after AT: agreed empty; or validators disagree from AT on
    bool interrupted;                    // the client sends, stops looking for a while, then picks it up again
    bool rival;                          // another computer with the same key sends something else at the same moment, and wins
    enum { NO_WALLET, NOBODY, AT_ONCE, LATER, UNKNOWN } thief; bool whole; enum { NO_STORE, WORKED, FAILED, LATE, LIAR, LITTLE, TOO_LITTLE, GONE, ALL_GONE, BOTH } store; // the payment is from a wallet, and somebody else sends what it signed. LITTLE: the first one declared too little. TOO_LITTLE: all did. GONE: the first one needed something archived. ALL_GONE: all did. BOTH: too little, then archived
    u64 dropped;                         // the validators agree to leave out what this ledger's set holds
    int due;                             // so many seconds ago the newest ledger closed, by our clock: the next one should be there, or the clock is wrong
} scenario;
static scenario S;
static int listen_on(u16 *port);
// What came of the client's transaction, which the validators have put where this process can see it, and a store that tells it.
static sent *shared;                                                           // the same as got, for the store
enum { FAILS = -2, LACKS = -3, ARCHIVED = -4, COSTS = -5 };                    // as core says it. COSTS: more rent than it offered
static i32 came(int k) {
    return S.store == FAILED || S.store == LIAR ? FAILS : S.store == TOO_LITTLE || ((S.store == LITTLE || S.store == BOTH) && !k) ? (k & 1 || S.store == BOTH ? COSTS : LACKS)
        : S.store == ALL_GONE || (S.store == GONE && !k) || (S.store == BOTH && k == 1) ? ARCHIVED : 0;
}
static void result_in(writer *w, int k, i32 how) {
    sha256_ctx s; u8 h[32];
    sha256_init(&s); sha256_update(&s, netid, 32); sha256_update(&s, got[k].b, got[k].n - 76); sha256_final(&s, h);
    w_raw(w, h, 32); w_u64(w, 5000);
    if (!how) { WORDS(w, 0, 1, 0, 24, 0); w_raw(w, theirs, 32); WORDS(w, 0); } else WORDS(w, -1u, 1, 0, 24, (u32)how, 0);
}
static void results_hash(u8 out[32], int k) {
    u8 b[200]; writer w = {.p = b, .cap = sizeof b};
    WORDS(&w, 1); result_in(&w, k, came(k)); sha256(out, b, w.len);
}
static usize set_of(u64 slot, bool planted, u8 *out, usize cap);
static void header_of(writer *w, u64 slot, const u8 set_hash[32], const u8 results_hash[32]);
static void store(int l) {
    static u8 set[32768], f[40000];
    for (int late = 0; ; ) {
        const int fd = accept(l, 0, 0); u8 q[1024] = {0}, h[32], r[32]; int ours = -1;
        sys_read(fd, q, sizeof q - 1);
        copy(got, shared, sizeof got);
        writer w = {.p = f, .cap = sizeof f, .len = 9};
        for (int t = 0; t < 4; t++) for (usize i = 0; q[i]; i++) { u8 name[32] = "--"; const usize k = 2 + digits((char *)name + 2, AT + (u32)t * WINDOW); copy(name + k, ".xdr.zst ", 9); if (i + k + 9 < sizeof q && equal(q + i, name, k + 9)) ours = t; }
        const u32 slot = AT + (u32)ours * WINDOW;
        if (ours < 0 || !got[ours].n || slot == S.dropped || (S.store == LATE && late++ < 2)) { put_all(fd, "HTTP/1.0 404 Not Found\r\n\r\n", 26); sys_close(fd); continue; }
        const usize n = set_of(slot, false, set, sizeof set);
        sha256(h, set, n); results_hash(r, ours);
        WORDS(&w, slot, slot, 1, 2, 0); w_raw(&w, theirs, 32); header_of(&w, slot, h, r); WORDS(&w, 0); w_raw(&w, set, n);
        WORDS(&w, 1, 0); result_in(&w, ours, S.store == LIAR ? 0 : came(ours)); WORDS(&w, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0);
        const u32 head = (u32)(w.len - 9) << 3 | 1;                            // one block, not packed
        copy(f, (u8[9]){0x28, 0xb5, 0x2f, 0xfd, 0, 0, (u8)head, (u8)(head >> 8), (u8)(head >> 16)}, 9);
        put_all(fd, "HTTP/1.0 200 OK\r\n\r\n", 19); put_all(fd, f, w.len); sys_close(fd);
    }
}

// ---- the ledger they pretend to have ---------------------------------------------------------------------------------

static void header_of(writer *w, u64 slot, const u8 set_hash[32], const u8 results_hash[32]) {
    static const u8 z[64];
    WORDS(w, 30); w_raw(w, z, 32);
    w_raw(w, set_hash, 32); w_u64(w, t0 + (slot - FIRST) * CLOSE_SECONDS); WORDS(w, 0, 1, 0); w_raw(w, VK[0].pub, 32); w_var(w, z, 64);
    w_raw(w, results_hash, 32); w_raw(w, z, 32); WORDS(w, (u32)slot); static const u8 rest[172]; w_raw(w, rest, 172);
}
static usize set_of(u64 slot, bool planted, u8 *out, usize cap) {
    writer w = {.p = out, .cap = cap};
    u8 previous[32] = {0}, other[600], h[32], no_results[32] = {0};
    const int k = turn(slot), last = turn(slot - 1);
    if (last >= 0) {
        static u8 at_set[32768];
        writer o = {.p = other, .cap = sizeof other};
        sha256(h, at_set, set_of(slot - 1, false, at_set, sizeof at_set));
        if (got[last].n) results_hash(no_results, last);
        header_of(&o, slot - 1, h, no_results);
        sha256(previous, other, o.len);
    }
    const u8 *tx = got[k < 0 ? 0 : k].b; const usize txn = got[k < 0 ? 0 : k].n; // but in LAST, what somebody else sends is the first one
    int what = planted ? INCLUDE : k >= 0 && txn ? (int)S.set : NOTHING;
    bool stolen = txn && ((slot == AT && S.thief == AT_ONCE) || (slot == LAST && S.thief == LATER));
    WORDS(&w, 1); w_raw(&w, previous, 32); WORDS(&w, 1, 0, 1, 0, 0, (u32)(what != NOTHING) + stolen);
    if (S.thief == UNKNOWN && slot == LAST) WORDS(&w, 7);   // something this program does not know
    if (stolen) { w_raw(&w, tx, txn); copy(w.p + w.len - txn + 8, theirs, 32); } // the same call and permission, from another account
    if (what == INCLUDE) w_raw(&w, tx, txn);
    if (what == CARRY) { // somebody's contract call with the client's whole transaction as an argument
        WORDS(&w, 2, 0); w_raw(&w, theirs, 32); WORDS(&w, 100, 0, 1, 0, 0, 1, 0, 24, 0, 1); w_raw(&w, theirs, 32);
        w_var(&w, "f", 1); WORDS(&w, 1, 13); w_var(&w, tx, txn); WORDS(&w, 0, 0, 0);
    }
    return w.len;
}
static usize vote(u8 *out, usize cap, int who, u64 slot, const u8 set[32], u64 close, const u8 *empty_after) {
    u8 value[256], sig[64] = {0}, payload[700];
    writer v = {.p = value, .cap = sizeof value}, w = {.p = out, .cap = cap};
    w_raw(&v, set, 32); w_u64(&v, close); WORDS(&v, 0);
    if (empty_after) { WORDS(&v, 2); w_raw(&v, set, 32); w_raw(&v, empty_after, 32); WORDS(&v, 30); } else WORDS(&v, 1);
    WORDS(&v, 0); w_raw(&v, VK[0].pub, 32); w_var(&v, sig, 64);
    WORDS(&w, 0); w_raw(&w, VK[who].pub, 32); w_u64(&w, slot); WORDS(&w, 2, 1); w_var(&w, value, v.len); WORDS(&w, 1); w_raw(&w, theirs, 32);
    copy(payload, netid, 32); store32be(payload + 32, 1); copy(payload + 36, out, w.len);
    ed25519_sign(sig, &VK[who], payload, 36 + w.len);
    w_var(&w, sig, 64);
    return w.len;
}

// ---- a fake validator ------------------------------------------------------------------------------------------------
// h honest   q honest but never accepts a transaction   n connects and says nothing   p signs 64 votes for far-off ledgers first
// s stops in the middle of a message   w answers with a set that has the transaction in it, whatever was asked for
// d votes for something else from ledger AT on, or if there is a store, once the second one is included   i has the wrong key   c has the right key but a forged certificate
// m sends a message with a bad MAC after a while   r repeats a message   o votes with last year's date

static session out_;                     // only its send half is used
static u8 frame[1 << 16], big[1 << 16];
static usize voted(u8 *out, usize cap, int who, u64 slot) {
    const char mode = S.validators[who];
    u8 h[32];
    sha256(h, big, set_of(slot, false, big, sizeof big));
    const u8 *previous = (S.then_empty && slot == AT + 1) || slot == S.dropped ? big + 4 : null; // the set starts with version, previous hash
    if (mode == 'd' && slot >= (S.store ? AT + WINDOW + 1 : AT)) h[0] ^= 1;
    return vote(out, cap, who, slot, h, t0 + slot * CLOSE_SECONDS - (u64)FIRST * CLOSE_SECONDS - (mode == 'o' ? 31536000 : 0), previous);
}
static void put(u32 type, const void *a, usize n) { overlay_send(&out_, type, a, n, null, 0); }
static void serve(int fd, int who, char mode) {
    u8 hello[600], reply[600], secret[32], pub[32], nonce[32], mark[4], ikm[96], key[32], info[66];
    static const u8 none[32];
    const keypair *me = &VK[mode == 'i' ? (who + 1) % 3 : who];
    sys_nonblock(fd, true);
    if (!tcp_recv(fd, mark, 4, now_ms() + 3000)) return;
    u32 n = load32be(mark) & 0x7fffffff;
    if (n > sizeof hello || !tcp_recv(fd, hello, n, now_ms() + 3000)) return;
    const u8 *their_pub = hello + n - 172, *their_nonce = hello + n - 64;
    sys_random(secret, 32); sys_random(nonce, 32); x25519_public(pub, secret);
    usize hn = hello_write(reply, sizeof reply, me, netid, pub, now_seconds() + 3600, nonce);
    if (mode == 'c') reply[hn - 32 - 32 - 20] ^= 1;                                       // inside the certificate's signature
    tcp_send(fd, reply, hn, now_ms() + 3000);
    x25519(ikm, secret, their_pub); copy(ikm + 32, their_pub, 32); copy(ikm + 64, pub, 32); hmac256(key, none, ikm, 96, null, 0);
    out_ = (session){.fd = fd};
    info[0] = 1; copy(info + 1, nonce, 32); copy(info + 33, their_nonce, 32); info[65] = 1; hmac256(out_.send_key, key, info, 66, null, 0);
    u8 grant[8]; __builtin_memset(grant, 0xff, 8);
    put(MSG_AUTH, "\0\0\0\xc8", 4); put(MSG_GRANT, grant, 8);
    if (mode == 's') { usleep(900000); put_all(fd, "\x80\0\x10\0", 4); usleep(60000000); return; }
    u8 e[1024];
    if (mode == 'p') for (u64 i = 0; i < 64; i++) put(MSG_SCP, e, vote(e, sizeof e, who, FIRST + 5000 + i, theirs, now_seconds(), null));
    int now = 0;
    const bool silent = mode == 'n' || mode == 'p';
    u64 next = PAST;
    while (now_ms() + (FIRST - PAST) * CLOSE_MS >= start + (next - PAST) * CLOSE_MS) next++; // what is past is told only to who asks
    for (;;) {
        if (out_.fd < 0) return;
        if (!silent && now_ms() + (FIRST - PAST) * CLOSE_MS >= start + (next - PAST) * CLOSE_MS) {
            if (mode == 'm' && next == FIRST) out_.send_key[0] ^= 1;
            if (mode == 'r' && next == FIRST) out_.send_seq--;
            put(MSG_SCP, e, voted(e, sizeof e, who, next));
            next++;
            continue;
        }
        if (!wait_for(fd, SYS_POLLIN, now_ms() + 20)) continue;
        if (!tcp_recv(fd, mark, 4, now_ms() + 3000)) return;
        n = load32be(mark) & 0x7fffffff;
        if (n > sizeof frame || !tcp_recv(fd, frame, n, now_ms() + 3000)) return;
        u32 type = load32be(frame + 12);
        if (type == MSG_TRANSACTION && (now = window_of(frame + 16)) < 4) { got[now].n = n - 48; copy(got[now].b, frame + 16, n - 48); shared[now] = got[now]; }
        if (type == MSG_GET_SCP_STATE && !silent) for (u64 s = PAST; s < next; s++) if (s >= load32be(frame + 16)) // the votes of all, as far as it has them
            for (int w = 0; w < 3; w++) if (S.validators[w] != 'n' && S.validators[w] != 'p') put(MSG_SCP, e, voted(e, sizeof e, w, s));
        if (type == MSG_DEMAND && got[now].n && mode == 'h') put(MSG_TRANSACTION, got[now].b, got[now].n);
        if (type == MSG_GET_TX_SET) {
            u8 h[32];
            if (mode == 'w' && got[0].n) { put(MSG_TX_SET, big, set_of(AT, true, big, sizeof big)); continue; }
            bool found = false;
            for (u64 s = PAST; s < next && !found; s++) {
                usize k = set_of(s, false, big, sizeof big);
                sha256(h, big, k);
                if ((found = equal(h, frame + 16, 32))) put(MSG_TX_SET, big, k);
            }
            u8 no[36] = {0, 0, 0, MSG_TX_SET};
            copy(no + 4, frame + 16, 32);
            if (!found) put(MSG_DONT_HAVE, no, 36);
        }
    }
}
static int listen_on(u16 *port) {
    u8 a[16], ip[4] = {127, 0, 0, 1};
    int fd = sys_socket(1), one = 1;
    setsockopt(fd, 0xffff, 4, &one, 4);
    for (*port = (u16)(20000 + now_ms() * 7 % 30000); ; ++*port) { sys_address(a, ip, *port); if (!bind(fd, a, 16)) break; }
    if (listen(fd, 8)) die("listen");
    return fd;
}

// ---- scenarios -------------------------------------------------------------------------------------------------------

static int failures;
static const char *FILE;                 // the client's key
static client C;
static transaction T;
static void check(bool ok, const char *what) {
    static char line[200]; usize n = 0;
    const char *parts[] = {ok ? "ok    " : "FAIL  ", S.name, ": ", what, "\n"};
    for (int i = 0; i < 5; i++) { usize k = str_len(parts[i]); copy(line + n, parts[i], k); n += k; }
    put_all(1, line, n); failures += !ok;    // one write, because scenarios run side by side
}
static const char *build(tx_params *p) {
    keypair k;
    *p = (tx_params){.inclusion_fee = 100};
    load_key(&k, FILE); copy(p->source, k.pub, 32);
    static wallet m; static request x; static token xlm; static permission by;
    token_xlm(&xlm, netid);
    holder to = {false, {0}};
    copy(to.key, theirs, 32);
    if (S.thief) {
        wallet_of(&m, netid, FILE, null); payment_of(&x, &xlm, &m, &m.at, &to, null, 5);
        by = x.by;
        p->by = &by;
    }
    const char *problem = prepare(&C, p);
    if (!problem && !(S.thief ? tx_ask(&T, netid, p, &k, &x) : tx_pay(&T, netid, p, &k, theirs, 5))) return "could not build it";
    return problem;
}
static const char *send_payment(receipt *r) {
    tx_params p, again;
    u8 first[32];
    const char *problem = build(&p);
    if (problem) return problem;
    check(p.max_ledger == LAST + 1 && !same_request(&C, &T, p.by, 0), "it is made for this window, and is new");
    if (S.due == 1) check(C.made >= FIRST, "it waits for the ledger that is due");
    static transaction kept;
    if (S.rival) {
        static transaction ours; ours = T;
        keypair k; load_key(&k, FILE);
        tx_pay(&T, netid, &p, &k, theirs, 6);
        broadcast(&C, MSG_TRANSACTION, tx_envelope(&T), tx_size(&T), null, 0);
        kept = T; T = ours;
        while (wait_final(&C, AT - 1, now_ms() + 3000) && !final_value(&C, AT)) { session *f; reader m; u32 type; client_step(&C, &f, &m, &type, now_ms() + 20); }
        const char *why = look(&C, &T, &p, AT, (zero(r, sizeof *r), r));
        check(!why && r->dead && r->overtaken && !r->ledger && !is_final(&C.seen, LAST), "a lost race is noticed at once");
        check(!build(&again) && again.seq == p.seq + 1 && again.max_ledger == p.max_ledger && !same_request(&C, &T, p.by, 0), "and the next try gets the next number");
        r->ledger = AT; T = kept;
        return null;
    }
    if (S.interrupted) {
        kept = T;
        broadcast(&C, MSG_TRANSACTION, tx_envelope(&T), tx_size(&T), null, 0); // and then this run is killed
        copy(first, T.hash, 32);
        check(!build(&again) && equal(first, T.hash, 32), "the same command again makes the very same transaction");
        if (S.set == INCLUDE) {
            check(wait_final(&C, AT, now_ms() + 3000) && !build(&again), "a third try, once it is included");
            const own_tx *o = same_request(&C, &T, p.by, 0);
            check(o && o->ledger == AT, "finds it in the right ledger");
            check(o && o->seq == p.seq, "with the first number");
            check(o && equal(o->hash, first, 32), "and the first hash");
            check(again.seq == p.seq + 1 && again.max_ledger == p.max_ledger, "and a second payment on purpose would get the next number");
            check(wait_final(&C, LAST, now_ms() + 3000) && !build(&again) && again.max_ledger == p.max_ledger + 8 && same_request(&C, &T, p.by, 0), "it is still found from the next window");
            check(wait_final(&C, AT + 7, now_ms() + 3000) && !build(&again), "a try 8 ledgers later");
            check(C.made != AT + 7 || same_request(&C, &T, p.by, 0), "still finds it");
            zero(r, sizeof *r); r->ledger = AT; T = kept;
            return null;
        }
    }
    if (S.validators[0] == 'w') C.supplier = 0;      // so that the liar is asked first
    u64 made = C.made;
    const char *why = submit(&C, &T, &p, r);
    check(!!why == !r->ledger && (r->ledger || r->dead || str_starts(why, "lost")), "its fate is reported as settled only when it is");
    if (why && !str_starts(why, "lost")) {
        check(is_final(&C.seen, LAST) && r->ledgers == LAST - made, "and as dead exactly when its window is over");
        check(!build(&again) && again.seq > p.seq && again.max_ledger == p.max_ledger + 8 && !same_request(&C, &T, p.by, 0), "the next try is a new one");
    }
    return why;
}
// Anybody can take what a wallet signed out of a transaction and send it in their own. Does the client always notice?
static void send_from_wallet(receipt *r) {
    tx_params p, again;
    const char *problem = build(&p);
    if (problem) { check(false, problem); return; }
    check(p.max_ledger == LAST + 1 && !same_request(&C, &T, p.by, 0) && !C.elsewhere, "it is made for this window, and is new");
    if (S.interrupted && !S.rival) {
        broadcast(&C, MSG_TRANSACTION, tx_envelope(&T), tx_size(&T), null, 0); // and then this run is killed
        for (u64 when = AT; when <= AT + 7; when += when == AT ? 1 : 6) {
            check(wait_final(&C, when, now_ms() + 3000) && !build(&again), "the same command again");
            check(C.made > AT + 7 || (C.elsewhere == (S.thief == AT_ONCE ? AT : 0) && !!same_request(&C, &T, again.by, 0) == (S.set == INCLUDE)), "sees who sent it");
        }
        return;
    }
    if (S.rival) {
        static transaction ours; ours = T;
        keypair k; load_key(&k, FILE);
        if (!S.interrupted) tx_pay(&T, netid, &p, &k, theirs, 6);
        broadcast(&C, MSG_TRANSACTION, tx_envelope(&T), tx_size(&T), null, 0);
        if (S.interrupted) {                               // that run was killed, and the next one starts before it is included
            check(!build(&again) && again.seq == p.seq && again.max_ledger == p.max_ledger && !equal(T.hash, ours.hash, 32), "the same command again signs the same permission, in another transaction");
            ours = T;
        }
        while (wait_final(&C, AT - 1, now_ms() + 3000) && !final_value(&C, AT)) { session *f; reader m; u32 type; client_step(&C, &f, &m, &type, now_ms() + 20); }
        zero(r, sizeof *r);
        if (S.interrupted) {
            check(!look(&C, &ours, &p, AT, r) && r->overtaken && r->dead && !r->elsewhere, "it does not take its own first try for somebody else's");
            const own_tx *o = build(&again) ? null : same_request(&C, &T, again.by, 0);
            check(o && o->ledger == AT && !C.elsewhere, "and then finds it");
            return;
        }
        check(!look(&C, &ours, &p, AT, r) && r->overtaken && !r->dead, "without its number it cannot be included, but what the wallet signed is still good");
        check(!look(&C, &ours, &p, LAST, r) && r->dead, "so it is only over when the window is");
        return;
    }
    const char *why = submit(&C, &T, &p, r);
    check(r->ledger == (S.set == INCLUDE ? AT : 0) && !why == (S.set == INCLUDE), "its own fate is right");
    check(r->elsewhere == (S.thief == AT_ONCE && S.dropped != AT ? AT : 0), "theirs is noticed if it is there");
    if (r->ledger) {
        check(outlast(&C, p.by, r) == (S.thief != UNKNOWN) && r->elsewhere == (S.thief == AT_ONCE ? AT : S.thief == LATER && S.dropped != LAST ? LAST : 0), "and so is one that comes later");
        check(S.thief == AT_ONCE || is_final(&C.seen, LAST), "because it looks until the permission has expired");
    }
}
// Whenever the client waits, which is when something from the network can come in: is a secret still anywhere in its memory? All that this
// test knows of them is turned around, so that it does not find itself.
extern int wait_for_real(sys_pollfd *, u32, int) __asm("_poll$NOCANCEL");
extern u8 DATA[] __asm("segment$start$__DATA"), DATA_END[] __asm("segment$end$__DATA"); extern void *pthread_self(void), *pthread_get_stackaddr_np(void *);
enum { FOUND_IT = 8 };
static bool HUNTING; static u64 not_secret[128]; static u32 secrets; static u8 may_be[1 << 16];
static void remember(const void *p, usize n) { for (usize i = 0; i + 8 <= n; i += 8) { u64 v; copy(&v, (const u8 *)p + i, 8); not_secret[secrets++] = ~v; may_be[v & 0xffff] = 1; } }
static void hunt_in(const u8 *p, const u8 *end) {
    for (; p + 8 <= end; p++) {
        const u64 v = load64le(p);
        if (!v) { p += 6; continue; }
        if (may_be[v & 0xffff]) for (u32 i = 0; i < secrets; i++) if (v == ~not_secret[i]) { print("a secret is in memory: number "); print_u64(i); print(p >= DATA && p < DATA_END ? ", in data\n" : ", on the stack\n"); sys_exit(FOUND_IT); }
    }
}
int poll(sys_pollfd *p, u32 n, int ms) {
    static u8 last[32]; static u32 calls; u8 here;
    if (HUNTING && (!(calls++ & 255) || !equal(last, TX.hash, 32))) {                                 // that is often enough, and always right after something was signed
        copy(last, TX.hash, 32);
        hunt_in(DATA, DATA_END); hunt_in(&here - (1 << 20), pthread_get_stackaddr_np(pthread_self()));
    }
    return wait_for_real(p, n, ms);
}
static __attribute__((noinline)) void learn_secrets(void) {
    static mldsa_key key;
    keypair k; u8 h[64]; sha512_ctx s; char text[57];
    load_key(&k, FILE); strkey_encode(text, STRKEY_SEED, k.seed); remember(text, 56); remember(k.seed, 32);
    sha512_init(&s); sha512_update(&s, k.seed, 32); sha512_final(&s, h); remember(h + 32, 32); ed25519_expand(h, k.seed); remember(h, 32);
    owner_key(&key, FILE); remember(key.key, 32); for (int i = 0; i < COLS; i++) remember(&key.s1[i], 32); for (int i = 0; i < ROWS; i++) remember(&key.s2[i], 32);
    wipe(&key, sizeof key); wipe(&k, sizeof k); wipe(h, 64); wipe(&s, sizeof s); wipe(text, 57);
}
static __attribute__((noinline)) void clean_stack(void) { u8 b[1 << 20]; wipe(b, sizeof b); }

// The whole command, as somebody would type it: it says success only if it was, says so if it cannot know, and a second time it sends nothing.
static bool says(const char *text, const char *what) { for (; *text; text++) if (str_starts(text, what)) return true; return false; }
static void whole(void) {
    static wallet m; static request x; static token xlm; static char text[8192];
    token_xlm(&xlm, netid);
    keypair k; u8 first[32];
    load_key(&k, FILE); wallet_of(&m, netid, FILE, null);
    const holder me = account_of(k.pub); holder to = {false, {0}}; copy(to.key, theirs, 32);
    wipe(&k, sizeof k);
    const bool fund = S.thief == NO_WALLET, again = (S.store == LITTLE || S.store == GONE || S.store == BOTH) && S.thief != LATER && !S.then_different;
    if (!payment_of(&x, &xlm, &m, fund ? &me : &m.at, fund ? &m.at : &to, null, 5)) { check(false, "could not ask"); return; }
    ON = &NET;
    const bool worked = S.store == WORKED || S.store == LATE || again, good = worked || (S.set == INCLUDE && S.thief <= NOBODY && !S.then_different && S.store == NO_STORE) || (S.store == LIAR);
    const bool more = S.store == WORKED && S.thief == NOBODY && !S.dropped;
    int status, child, server = 0, l, out[2];
    if (!S.store) NET.web_port = 1;                                            // refuses. A port that was just given back could become that of another store, which then counts one request too many
    else { l = listen_on(&NET.web_port); if (!(server = fork())) store(l); sys_close(l); }
    pipe(out);
    if (!(child = fork())) {
        dup2(out[1], 1);
        HUNTING = true;
        if (!deliver(null, FILE, fund ? null : &x.by, fund ? tx_fund : tx_ask, &x)) sys_exit(9);
        if (!good) sys_exit(S.then_different && unproven ? UNSURE : 4);         // it should have stopped there, and not only the second time
        copy(first, TX.hash, 32);
        if (deliver(null, FILE, fund ? null : &x.by, fund ? tx_fund : tx_ask, &x)) sys_exit(5);
        if (unproven == worked) sys_exit(7);                                   // pq exits with 0 only if it is proven
        if (!equal(first, TX.hash, 32)) sys_exit(6);
        if (more) {                                                            // and once more on purpose, but that too only once
            once_more(&x.by, AT);
            if (!deliver(null, FILE, &x.by, tx_ask, &x) || equal(first, TX.hash, 32)) sys_exit(10);
            if (deliver(null, FILE, &x.by, tx_ask, &x)) sys_exit(11);
        }
        sys_exit(0);
    }
    sys_close(out[1]);
    for (i64 n = 0, got; (got = sys_read(out[0], text + n, (usize)(sizeof text - 1 - (usize)n))) > 0; ) n += got;
    waitpid(child, &status, 0); status = status >> 8 & 255;
    if (server) { kill(server, 9); waitpid(server, null, 0); }
    check(status != FOUND_IT, "no key is in memory while it waits");
    check(status == (good ? 0 : S.then_different || S.thief > NOBODY ? UNSURE : 1), good ? "sends it once, and not again" : "does not call it done");
    check(says(text, "succeeded") == worked && says(text, "failed") == (S.store == FAILED || S.store == TOO_LITTLE || S.store == ALL_GONE), "says what came of it if that is proven, and only then");
    if (S.set != INCLUDE || S.then_different) return;
    int sends = 0, little = 0, gone = 0; bool as_told = true;
    for (int i = 0; i < 4 && shared[i].n; i++, sends++) {
        const u8 *work = shared[i].b + shared[i].n - 96; reader e = r_over(shared[i].b, shared[i].n);
        walk(&e, "iMilUN*q");                                                   // to what it declares: 1, whether there is a list of archived entries, ...
        const u8 *once = shared[0].b + shared[0].n - 96;                        // instructions, bytes read, bytes written, and the most that it may cost
        const u32 back = gone ? RESTORE_BYTES : 0;
        as_told &= load32be(work) == load32be(once) << little && load32be(work + 4) == (load32be(once + 4) + back) << little && load32be(work + 8) == (load32be(once + 8) + back) << little;
        as_told &= !load32be(work + 12) && load32be(work + 16) == (load32be(once + 16) + (gone ? RESTORE_FEE : 0)) << little && load32be(e.p) == 1 && load32be(e.p + 4) == !!gone;
        little += came(i) == LACKS || came(i) == COSTS; gone += came(i) == ARCHIVED;
    }
    check(sends == (S.store == TOO_LITTLE ? 4 : S.store == BOTH ? 3 : again || S.store == ALL_GONE || S.dropped || more ? 2 : 1), "sends another one only if the first was left out, had declared too little or needed something archived, and cannot count");
    check(S.dropped || as_told, "with twice as much, or with what is archived, and only if it was that");
}
// Why a ledger's file could not be had. "Not published yet" is something to wait for, no answer is not.
static void downloads(void) {
    static const struct { const char *says, *what; result_status is; } answers[] = {
        {"HTTP/1.1 404 Not Found\r\nX: y\r\n\r\n", "404: it is not published yet", RESULT_NOT_PUBLISHED}, {"HTTP/1.1 503 Slow Down\r\n\r\n", "503: no answer", RESULT_NOT_READ},
        {"", "nothing: no answer", RESULT_NOT_READ}, {"HTTP/1.1 4", "a broken line: no answer", RESULT_NOT_READ}, {"HTTP/1.1 200 OK\r\nX: y", "no body: no answer", RESULT_NOT_READ},
        {"HTTP/1.1 200 OK\r\n\r\n", "an empty file: no answer", RESULT_NOT_READ}, {"HTTP/1.1 200 OK\r\n\r\n\x28\xb5\x2f\xfd", "half a file: no answer", RESULT_NOT_READ},
    };
    reader did; u8 h[32] = {0}, before[32], q[1024]; u16 port = 0; int server;
    const int l = listen_on(&port);
    if (!(server = fork())) for (usize i = 0; i < countof(answers); i++) { const int fd = accept(l, 0, 0); sys_read(fd, q, sizeof q); put_all(fd, answers[i].says, str_len(answers[i].says)); sys_close(fd); if (i + 1 == countof(answers)) sys_exit(0); }
    sys_close(l); S.name = "a download"; NET.web_port = port;
    for (usize i = 0; i < countof(answers); i++) check(fetch_ledger(&NET, AT, h, &did, before) == answers[i].is, answers[i].what);
    waitpid(server, null, 0); NET.web_port = 1;
    check(fetch_ledger(&NET, AT, h, &did, before) == RESULT_NOT_READ, "refused: no answer");
}
static void run(void) {
    if (S.whole) { whole(); return; }
    receipt r;
    u64 begun = now_ms();
    int open = client_open(&C, &NET);
    char odd = 'h';
    int who = 0;
    for (int i = 0; i < 3; i++) if (S.validators[i] != 'h' && S.validators[i] != 'q') { odd = S.validators[i]; who = i; }
    if (odd == 'i' || odd == 'c') {
        check(open == 2 && str_starts(C.peer[who].error, odd == 'i' ? "peer is not who" : "peer's certificate"), "was refused at the door");
        return;
    }
    check(open == 3, "all three connect");
    if (S.thief) { send_from_wallet(&r); return; }
    const char *why = send_payment(&r);
    if (S.then_different) { check(why && str_starts(why, "lost"), "one vote each for different ledgers decides nothing"); return; }
    if (S.set == INCLUDE && !S.dropped) {
        check(!why && r.ledger == AT, why ? why : "included, in the right ledger");
        if (why) return;
        check(now_ms() - begun < 6000, "without waiting for anyone");
        u8 h[32], set[8192], header[600], none[32] = {0};
        writer w = {.p = header, .cap = sizeof header};
        got[0].n = tx_size(&T); copy(got[0].b, tx_envelope(&T), tx_size(&T));
        sha256(h, set, set_of(AT, false, set, sizeof set));
        results_hash(none, 0); header_of(&w, AT, h, none);
        sha256(h, header, w.len);
        check(anchor(&C, &r) && equal(r.header_hash, h, 32), "and the next ledger gives its header's hash");
    } else check(why && str_starts(why, S.validators[0] == 'q' ? "no validator accepted it" : "a validator accepted it, but"), why ? why : "it was called included, and was not");
    if (odd == 'm' || odd == 'r') check(C.peer[who].error && str_starts(C.peer[who].error, "message failed"), "and the forger was dropped");
}


static const scenario ALL[] = {
    {"honest", "hhh", INCLUDE, 0, 0, 0, 0, 0}, {"next ledger empty", "hhh", INCLUDE, 1, 0, 0, 0, 0}, {"carried inside another call", "hhh", CARRY, 0, 0, 0, 0, 0},
    {"accepted, never included", "hhh", NOTHING, 0, 0, 0, 0, 0}, {"never accepted", "qqq", NOTHING, 0, 0, 0, 0, 0}, {"votes for far-off ledgers", "phh", INCLUDE, 0, 0, 0, 0, 0}, {"the first one says nothing", "nhh", INCLUDE}, {"interrupted, and then the first one says nothing", "nhh", INCLUDE, .interrupted = true},
    {"stops mid-message", "shh", INCLUDE, 0, 0, 0, 0, 0}, {"false set", "whh", NOTHING, 0, 0, 0, 0, 0}, {"false set, interrupted", "whh", NOTHING, 0, 0, 1, 0, 0}, {"disagreement", "hdn", INCLUDE, 0, 1, 0, 0, 0},
    {"wrong key", "hhi", NOTHING, 0, 0, 0, 0, 0}, {"forged certificate", "hhc", NOTHING, 0, 0, 0, 0, 0}, {"bad MAC", "hhm", INCLUDE, 0, 0, 0, 0, 0}, {"repeated message", "hhr", INCLUDE, 0, 0, 0, 0, 0},
    {"last year's votes", "hho", INCLUDE, 0, 0, 0, 0, 0},  {"the next ledger is due", "hhh", INCLUDE, .due = 1}, {"our clock is a minute fast", "hhh", INCLUDE, .due = 60},
    {"interrupted, was included", "hhh", INCLUDE, 0, 0, 1, 0, 0}, {"interrupted, expires", "hhh", NOTHING, 0, 0, 1, 0, 0}, {"a rival", "hhh", INCLUDE, 0, 0, 0, 1, 0},
    {"a wallet, no thief", "hhh", INCLUDE, 0, 0, 0, 0, NOBODY, 0}, {"a wallet, a thief is first", "hhh", NOTHING, 0, 0, 0, 0, AT_ONCE}, {"a wallet, a thief as well", "hhh", INCLUDE, 0, 0, 0, 0, AT_ONCE},
    {"a wallet, a thief is later", "hhh", INCLUDE, 0, 0, 0, 0, LATER}, {"a wallet, interrupted", "hhh", INCLUDE, 0, 0, 1, 0, NOBODY, 0}, {"a wallet, interrupted by a thief", "hhh", NOTHING, 0, 0, 1, 0, AT_ONCE},
    {"a wallet, interrupted, both", "hhh", INCLUDE, 0, 0, 1, 0, AT_ONCE}, {"a wallet, a rival", "hhh", INCLUDE, 0, 0, 0, 1, NOBODY, 0},
    {"a wallet, an unreadable ledger later", "hhh", INCLUDE, 0, 0, 0, 0, UNKNOWN},
    {"a wallet, interrupted early", "hhh", INCLUDE, 0, 0, 1, 1, NOBODY, 0},
    {"whole payment", "hhh", INCLUDE, 0, 0, 0, 0, NOBODY, 1}, {"whole funding", "hhh", INCLUDE, 0, 0, 0, 0, NO_WALLET, 1}, {"whole, a thief is first", "hhh", NOTHING, 0, 0, 0, 0, AT_ONCE, 1},
    {"whole, a thief as well", "hhh", INCLUDE, 0, 0, 0, 0, AT_ONCE, 1}, {"whole, a thief is later", "hhh", INCLUDE, 0, 0, 0, 0, LATER, 1}, {"whole, never accepted", "qqq", NOTHING, 0, 0, 0, 0, NOBODY, 1},
    {"whole, an unreadable ledger later", "hhh", INCLUDE, 0, 0, 0, 0, UNKNOWN, 1}, {"whole, disagreement", "hdn", INCLUDE, 0, 1, 0, 0, NOBODY, 1},
    {"whole payment, and it worked", "hhh", INCLUDE, 0, 0, 0, 0, NOBODY, 1, WORKED}, {"whole funding, and it worked", "hhh", INCLUDE, 0, 0, 0, 0, NO_WALLET, 1, WORKED},
    {"whole payment, it worked, known late", "hhh", INCLUDE, 0, 0, 0, 0, NOBODY, 1, LATE}, {"whole, a thief as well, but ours worked", "hhh", INCLUDE, 0, 0, 0, 0, LATER, 1, WORKED},
    {"whole payment, it failed", "hhh", INCLUDE, 0, 0, 0, 0, NOBODY, 1, FAILED}, {"whole funding, it failed", "hhh", INCLUDE, 0, 0, 0, 0, NO_WALLET, 1, FAILED},
    {"dropped", "hhh", INCLUDE, .dropped = AT}, {"a wallet, a thief is later, but dropped", "hhh", INCLUDE, .thief = LATER, .dropped = LAST}, {"a wallet, a thief is first, but dropped", "hhh", NOTHING, .thief = AT_ONCE, .dropped = AT},
    {"whole payment, dropped, then it worked", "hhh", INCLUDE, .thief = NOBODY, .whole = 1, .store = WORKED, .dropped = AT},
    {"whole payment, too little at first", "hhh", INCLUDE, .thief = NOBODY, .whole = 1, .store = LITTLE}, {"whole funding, too little at first", "hhh", INCLUDE, .thief = NO_WALLET, .whole = 1, .store = LITTLE},
    {"whole payment, always too little", "hhh", INCLUDE, .thief = NOBODY, .whole = 1, .store = TOO_LITTLE}, {"whole, too little, and a thief later", "hhh", INCLUDE, .thief = LATER, .whole = 1, .store = LITTLE},
    {"whole payment, archived at first", "hhh", INCLUDE, .thief = NOBODY, .whole = 1, .store = GONE}, {"whole funding, archived at first", "hhh", INCLUDE, .thief = NO_WALLET, .whole = 1, .store = GONE}, {"whole payment, archived at first, and a thief later", "hhh", INCLUDE, .thief = LATER, .whole = 1, .store = GONE},
    {"whole payment, still archived", "hhh", INCLUDE, .thief = NOBODY, .whole = 1, .store = ALL_GONE}, {"whole payment, too little, then archived", "hhh", INCLUDE, .thief = NOBODY, .whole = 1, .store = BOTH},
    {"whole funding, too little, then archived", "hhh", INCLUDE, .thief = NO_WALLET, .whole = 1, .store = BOTH},
    {"whole funding, too little at first, then disagreement", "hdn", INCLUDE, .then_different = 1, .thief = NO_WALLET, .whole = 1, .store = LITTLE},
    {"whole, it failed, and a thief later", "hhh", INCLUDE, 0, 0, 0, 0, LATER, 1, FAILED}, {"whole payment, the store lies", "hhh", INCLUDE, 0, 0, 0, 0, NOBODY, 1, LIAR},
};
ENTRY {
    (void)argc;
    { u8 seed[32]; sha256(seed, "a client among liars", 20); FILE = key_file(argv[0], seed); wipe(seed, sizeof seed); }
    learn_secrets(); clean_stack();
    network_id(netid, NET.passphrase);
    __builtin_memset(theirs, 0x77, 32);
    for (int i = 0; i < 3; i++) { u8 seed[32]; __builtin_memset(seed, 41 + i, 32); keypair_from_seed(&VK[i], seed); NET.v[i].host = "127.0.0.1"; copy(NET.v[i].id, VK[i].pub, 32); }
    downloads();
    int child[countof(ALL)], status, bad = 0;
    for (usize i = 0; i < countof(ALL); i++) {
        usleep(3000);
        if ((child[i] = fork())) continue;
        S = ALL[i];
        if (S.due > 1) live_ms = CLOSE_MS / 2;
        t0 = now_seconds() - S.due; start = now_ms() + 700; shared = mmap(0, sizeof got, 3, 0x1001, -1, 0);
        int l = listen_on(&NET.port), kids[8], n = 0, us = fork();
        if (!us) { sys_close(l); run(); sys_exit(failures != 0); }
        for (;;) { // validators, in the order the client connects to them; a refused one is tried again
            sys_pollfd p = {l, SYS_POLLIN, 0};
            if (sys_poll(&p, 1, 50) > 0 && n < 8) { int fd = accept(l, 0, 0); if (!(kids[n] = fork())) { serve(fd, n < 3 ? n : 2, S.validators[n < 3 ? n : 2]); sys_exit(0); } n++; sys_close(fd); }
            if (waitpid(us, &status, 1) == us) break;
        }
        for (int k = 0; k < n; k++) kill(kids[k], 9);
        sys_exit(status != 0);
    }
    for (usize i = 0; i < countof(ALL); i++) { waitpid(child[i], &status, 0); bad += status != 0; }
    bad += failures;
    print(bad ? "FAILED\n" : "all passed\n");
    return bad != 0;
}
