// The real client against validators and a store that lie. Every scenario forks three fake validators onto this machine
// and runs the client in the parent. macOS only: it borrows a few functions from libSystem that the project never uses.
#define LOST_MS 4000
#define PROOF_MS 600
#define PATIENCE_MS 200
#define TESTING
#include "../pq/pq.c"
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
static network NET = {"fake", "a network of liars", "127.0.0.1", "/", 0, 0, 2, 3, {{0}}};
static keypair VK[3];
extern void *mmap(void *, usize, int, int, int, i64); extern int pipe(int *), dup2(int, int);
static u8 netid[32], theirs[32];
static u64 t0, start;                    // close time of FIRST, and when it happens here
static u8 tx[8192]; static usize txn;    // the client's transaction, once a validator has it

typedef struct {
    const char *name, *validators;       // one letter each, see serve()
    enum { NOTHING, INCLUDE, CARRY } set; // what ledger AT holds
    bool then_empty, then_different;     // the ledger after AT: agreed empty; or validators disagree from AT on
    bool interrupted;                    // the client sends, stops looking for a while, then picks it up again
    bool rival;                          // another computer with the same key sends something else at the same moment, and wins
    enum { NO_WALLET, NOBODY, AT_ONCE, LATER, UNKNOWN } thief; bool whole; enum { NO_STORE, WORKED, FAILED, LATE, LIAR } store; // the payment is from a wallet, and somebody else sends what it signed
} scenario;
static scenario S;
static int listen_on(u16 *port);
// What came of the client's transaction, which the validators have put where this process can see it, and a store that tells it.
static u8 *shared;                                                             // its size, and the transaction, for the store
static void result_in(writer *w, bool worked) {
    sha256_ctx s; u8 h[32];
    sha256_init(&s); sha256_update(&s, netid, 32); sha256_update(&s, tx, txn - 76); sha256_final(&s, h);
    w_raw(w, h, 32); w_u64(w, 5000);
    if (worked) { WORDS(w, 0, 1, 0, 24, 0); w_raw(w, theirs, 32); WORDS(w, 0); } else WORDS(w, -1u, 1, 0, 24, -2u, 0);
}
static void results_hash(u8 out[32]) {
    u8 b[200]; writer w = {.p = b, .cap = sizeof b};
    WORDS(&w, 1); result_in(&w, S.store != FAILED && S.store != LIAR); sha256(out, b, w.len);
}
static usize set_of(u64 slot, bool planted, u8 *out, usize cap);
static void header_of_at(writer *w, const u8 set_hash[32], const u8 results_hash[32]);
static void store(int l) {
    static u8 set[32768], f[40000];
    for (int asked = 0; ; asked++) {
        const int fd = accept(l, 0, 0); u8 q[1024] = {0}, h[32], r[32]; bool ours = false;
        sys_read(fd, q, sizeof q - 1);
        txn = *(usize *)shared; copy(tx, shared + 8, txn);
        const usize n = set_of(AT, false, set, sizeof set);
        writer w = {.p = f, .cap = sizeof f, .len = 9};
        for (usize i = 0; q[i]; i++) { u8 name[32] = "--"; const usize k = 2 + digits((char *)name + 2, AT); copy(name + k, ".xdr.zst ", 9); ours |= i + k + 9 < sizeof q && equal(q + i, name, k + 9); }
        if (!ours || (S.store == LATE && asked < 2)) { put_all(fd, "HTTP/1.0 404 Not Found\r\n\r\n", 26); sys_close(fd); continue; }
        sha256(h, set, n); results_hash(r);
        WORDS(&w, AT, AT, 1, 2, 0); w_raw(&w, theirs, 32); header_of_at(&w, h, r); WORDS(&w, 0); w_raw(&w, set, n);
        WORDS(&w, 1, 0); result_in(&w, S.store != FAILED); WORDS(&w, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0);
        const u32 head = (u32)(w.len - 9) << 3 | 1;                            // one block, not packed
        copy(f, (u8[9]){0x28, 0xb5, 0x2f, 0xfd, 0, 0, (u8)head, (u8)(head >> 8), (u8)(head >> 16)}, 9);
        put_all(fd, "HTTP/1.0 200 OK\r\n\r\n", 19); put_all(fd, f, w.len); sys_close(fd);
    }
}

// ---- the ledger they pretend to have ---------------------------------------------------------------------------------

static void header_of_at(writer *w, const u8 set_hash[32], const u8 results_hash[32]) {
    static const u8 z[64];
    WORDS(w, 30); w_raw(w, z, 32);
    w_raw(w, set_hash, 32); w_u64(w, t0 + (AT - FIRST) * CLOSE_SECONDS); WORDS(w, 0, 1, 0); w_raw(w, VK[0].pub, 32); w_var(w, z, 64);
    w_raw(w, results_hash, 32); w_raw(w, z, 32); WORDS(w, AT); static const u8 rest[172]; w_raw(w, rest, 172);
}
static usize set_of(u64 slot, bool planted, u8 *out, usize cap) {
    writer w = {.p = out, .cap = cap};
    u8 previous[32] = {0}, other[600], h[32], no_results[32] = {0};
    if (slot == AT + 1) {
        static u8 at_set[32768];
        writer o = {.p = other, .cap = sizeof other};
        sha256(h, at_set, set_of(AT, false, at_set, sizeof at_set));
        if (txn) results_hash(no_results);
        header_of_at(&o, h, no_results);
        sha256(previous, other, o.len);
    }
    int what = planted ? INCLUDE : slot == AT && txn ? (int)S.set : NOTHING;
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
// d votes for something else from ledger AT on   i has the wrong key   c has the right key but a forged certificate
// m sends a message with a bad MAC after a while   r repeats a message   o votes with last year's date

static session out_;                     // only its send half is used
static u8 frame[1 << 16], big[1 << 16];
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
    for (u64 next = PAST; ; ) {                                                           // the past is told at once
        if (out_.fd < 0) return;
        if (mode != 'n' && mode != 'p' && now_ms() + (FIRST - PAST) * CLOSE_MS >= start + (next - PAST) * CLOSE_MS) {
            u8 h[32];
            sha256(h, big, set_of(next, false, big, sizeof big));
            const u8 *previous = S.then_empty && next == AT + 1 ? big + 4 : null;         // the set starts with version, previous hash
            if (mode == 'd' && next >= AT) h[0] ^= 1;
            if (mode == 'm' && next == FIRST) out_.send_key[0] ^= 1;
            if (mode == 'r' && next == FIRST) out_.send_seq--;
            put(MSG_SCP, e, vote(e, sizeof e, who, next, h, t0 + next * CLOSE_SECONDS - (u64)FIRST * CLOSE_SECONDS - (mode == 'o' ? 31536000 : 0), previous));
            next++;
            continue;
        }
        if (!wait_for(fd, SYS_POLLIN, now_ms() + 20)) continue;
        if (!tcp_recv(fd, mark, 4, now_ms() + 3000)) return;
        n = load32be(mark) & 0x7fffffff;
        if (n > sizeof frame || !tcp_recv(fd, frame, n, now_ms() + 3000)) return;
        u32 type = load32be(frame + 12);
        if (type == MSG_TRANSACTION) { txn = n - 48; copy(tx, frame + 16, txn); copy(shared + 8, tx, txn); *(usize *)shared = txn; }
        if (type == MSG_DEMAND && txn && mode == 'h') put(MSG_TRANSACTION, tx, txn);
        if (type == MSG_GET_TX_SET) {
            u8 h[32];
            if (mode == 'w' && txn) { put(MSG_TX_SET, big, set_of(AT, true, big, sizeof big)); continue; }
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
static client C;
static transaction T;
static void check(bool ok, const char *what) {
    static char line[200]; usize n = 0;
    const char *parts[] = {ok ? "ok    " : "FAIL  ", S.name, ": ", what, "\n"};
    for (int i = 0; i < 5; i++) { usize k = str_len(parts[i]); copy(line + n, parts[i], k); n += k; }
    put_all(1, line, n); failures += !ok;    // one write, because scenarios run side by side
}
static const char *build(tx_params *p) {
    keypair k; u8 seed[32] = {9};
    *p = (tx_params){.inclusion_fee = 100};
    keypair_from_seed(&k, seed); copy(p->source, k.pub, 32);
    static wallet m; static request x; static permission by;
    holder to = {false, {0}};
    copy(to.key, theirs, 32);
    if (S.thief) {
        wallet_of(&m, netid, &k, null); payment_of(&x, netid, &m, &m.at, &to, 5);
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
    check(p.max_ledger == LAST + 1 && !same_request(&C, &T, p.by), "it is made for this window, and is new");
    static transaction kept;
    if (S.rival) {
        static transaction ours; ours = T;
        keypair k; u8 seed[32] = {9};
        keypair_from_seed(&k, seed);
        tx_pay(&T, netid, &p, &k, theirs, 6);
        broadcast(&C, MSG_TRANSACTION, tx_envelope(&T), tx_size(&T), null, 0);
        kept = T; T = ours;
        while (wait_final(&C, AT - 1, now_ms() + 3000) && !final_value(&C, AT)) { session *f; reader m; u32 type; client_step(&C, &f, &m, &type, now_ms() + 20); }
        const char *why = look(&C, &T, &p, AT, (zero(r, sizeof *r), r));
        check(!why && r->dead && r->overtaken && !r->ledger && !is_final(&C.seen, LAST), "a lost race is noticed at once");
        check(!build(&again) && again.seq == p.seq + 1 && again.max_ledger == p.max_ledger && !same_request(&C, &T, p.by), "and the next try gets the next number");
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
            const own_tx *o = same_request(&C, &T, p.by);
            check(o && o->ledger == AT, "finds it in the right ledger");
            check(o && o->seq == p.seq, "with the first number");
            check(o && equal(o->hash, first, 32), "and the first hash");
            check(again.seq == p.seq + 1 && again.max_ledger == p.max_ledger, "and a second payment on purpose would get the next number");
            check(wait_final(&C, LAST, now_ms() + 3000) && !build(&again) && again.max_ledger == p.max_ledger + 8 && same_request(&C, &T, p.by), "it is still found from the next window");
            check(wait_final(&C, AT + 7, now_ms() + 3000) && !build(&again), "a try 8 ledgers later");
            check(C.made != AT + 7 || same_request(&C, &T, p.by), "still finds it");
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
        check(!build(&again) && again.seq > p.seq && again.max_ledger == p.max_ledger + 8 && !same_request(&C, &T, p.by), "the next try is a new one");
    }
    return why;
}
// Anybody can take what a wallet signed out of a transaction and send it in their own. Does the client always notice?
static void send_from_wallet(receipt *r) {
    tx_params p, again;
    const char *problem = build(&p);
    if (problem) { check(false, problem); return; }
    check(p.max_ledger == LAST + 1 && !same_request(&C, &T, p.by) && !C.elsewhere, "it is made for this window, and is new");
    if (S.interrupted && !S.rival) {
        broadcast(&C, MSG_TRANSACTION, tx_envelope(&T), tx_size(&T), null, 0); // and then this run is killed
        for (u64 when = AT; when <= AT + 7; when += when == AT ? 1 : 6) {
            check(wait_final(&C, when, now_ms() + 3000) && !build(&again), "the same command again");
            check(C.made > AT + 7 || (C.elsewhere == (S.thief == AT_ONCE ? AT : 0) && !!same_request(&C, &T, again.by) == (S.set == INCLUDE)), "sees who sent it");
        }
        return;
    }
    if (S.rival) {
        static transaction ours; ours = T;
        keypair k; u8 seed[32] = {9};
        keypair_from_seed(&k, seed);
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
            const own_tx *o = build(&again) ? null : same_request(&C, &T, again.by);
            check(o && o->ledger == AT && !C.elsewhere, "and then finds it");
            return;
        }
        check(!look(&C, &ours, &p, AT, r) && r->overtaken && !r->dead, "without its number it cannot be included, but what the wallet signed is still good");
        check(!look(&C, &ours, &p, LAST, r) && r->dead, "so it is only over when the window is");
        return;
    }
    const char *why = submit(&C, &T, &p, r);
    check(r->ledger == (S.set == INCLUDE ? AT : 0) && !why == (S.set == INCLUDE), "its own fate is right");
    check(r->elsewhere == (S.thief == AT_ONCE ? AT : 0), "theirs is noticed if it is there");
    if (r->ledger) {
        check(outlast(&C, p.by, r) == (S.thief != UNKNOWN) && r->elsewhere == (S.thief == AT_ONCE ? AT : S.thief == LATER ? LAST : 0), "and so is one that comes later");
        check(S.thief == AT_ONCE || is_final(&C.seen, LAST), "because it looks until the permission has expired");
    }
}
// The whole command, as somebody would type it: it says success only if it was, says so if it cannot know, and a second time it sends nothing.
static bool says(const char *text, const char *what) { for (; *text; text++) if (str_starts(text, what)) return true; return false; }
static void whole(void) {
    static wallet m; static request x; static char text[4096];
    keypair k; u8 seed[32] = {9}, first[32];
    keypair_from_seed(&k, seed); wallet_of(&m, netid, &k, null);
    const holder me = account_of(k.pub); holder to = {false, {0}}; copy(to.key, theirs, 32);
    const bool fund = S.thief == NO_WALLET;
    if (!payment_of(&x, netid, &m, fund ? &me : &m.at, fund ? &m.at : &to, 5)) { check(false, "could not ask"); return; }
    ON = &NET;
    const bool worked = S.store == WORKED || S.store == LATE, good = worked || (S.set == INCLUDE && S.thief <= NOBODY && !S.then_different && S.store != FAILED);
    int status, child, server = 0, l, out[2];
    if (!S.store) NET.web_port = 1;                                            // refuses. A port that was just given back could become that of another store, which then counts one request too many
    else { l = listen_on(&NET.web_port); if (!(server = fork())) store(l); sys_close(l); }
    pipe(out);
    if (!(child = fork())) {
        dup2(out[1], 1);
        if (!deliver(null, &k, fund ? null : &x.by, fund ? tx_fund : tx_ask, &x)) sys_exit(3);
        if (!good) sys_exit(4);                                                // it should have stopped there, and not only the second time
        copy(first, TX.hash, 32);
        if (deliver(null, &k, fund ? null : &x.by, fund ? tx_fund : tx_ask, &x)) sys_exit(5);
        if (unproven == worked) sys_exit(7);                                   // pq exits with 0 only if it is proven
        sys_exit(equal(first, TX.hash, 32) ? 0 : 6);
    }
    sys_close(out[1]);
    for (i64 n = 0, got; (got = sys_read(out[0], text + n, (usize)(sizeof text - 1 - (usize)n))) > 0; ) n += got;
    waitpid(child, &status, 0); status = status >> 8 & 255;
    if (server) { kill(server, 9); waitpid(server, null, 0); }
    check(status == (good ? 0 : S.then_different || S.thief > NOBODY ? UNSURE : 1), good ? "sends it once, and not again" : "does not call it done");
    check(says(text, "succeeded") == worked && says(text, "failed") == (S.store == FAILED), "says what came of it if that is proven, and only then");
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
    if (S.set == INCLUDE) {
        check(!why && r.ledger == AT, why ? why : "included, in the right ledger");
        if (why) return;
        check(now_ms() - begun < 6000, "without waiting for anyone");
        u8 h[32], set[8192], header[600], none[32] = {0};
        writer w = {.p = header, .cap = sizeof header};
        txn = tx_size(&T); copy(tx, tx_envelope(&T), txn);
        sha256(h, set, set_of(AT, false, set, sizeof set));
        results_hash(none); header_of_at(&w, h, none);
        sha256(h, header, w.len);
        check(anchor(&C, &r) && equal(r.header_hash, h, 32), "and the next ledger gives its header's hash");
    } else check(why && str_starts(why, S.validators[0] == 'q' ? "no validator accepted it" : "a validator accepted it, but"), why ? why : "it was called included, and was not");
    if (odd == 'm' || odd == 'r') check(C.peer[who].error && str_starts(C.peer[who].error, "message failed"), "and the forger was dropped");
}


static const scenario ALL[] = {
    {"honest", "hhh", INCLUDE, 0, 0, 0, 0, 0}, {"next ledger empty", "hhh", INCLUDE, 1, 0, 0, 0, 0}, {"carried inside another call", "hhh", CARRY, 0, 0, 0, 0, 0},
    {"accepted, never included", "hhh", NOTHING, 0, 0, 0, 0, 0}, {"never accepted", "qqq", NOTHING, 0, 0, 0, 0, 0}, {"votes for far-off ledgers", "phh", INCLUDE, 0, 0, 0, 0, 0},
    {"stops mid-message", "shh", INCLUDE, 0, 0, 0, 0, 0}, {"false set", "whh", NOTHING, 0, 0, 0, 0, 0}, {"false set, interrupted", "whh", NOTHING, 0, 0, 1, 0, 0}, {"disagreement", "hdn", INCLUDE, 0, 1, 0, 0, 0},
    {"wrong key", "hhi", NOTHING, 0, 0, 0, 0, 0}, {"forged certificate", "hhc", NOTHING, 0, 0, 0, 0, 0}, {"bad MAC", "hhm", INCLUDE, 0, 0, 0, 0, 0}, {"repeated message", "hhr", INCLUDE, 0, 0, 0, 0, 0},
    {"last year's votes", "hho", INCLUDE, 0, 0, 0, 0, 0},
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
    {"whole, it failed, and a thief later", "hhh", INCLUDE, 0, 0, 0, 0, LATER, 1, FAILED}, {"whole payment, the store lies", "hhh", INCLUDE, 0, 0, 0, 0, NOBODY, 1, LIAR},
};
ENTRY {
    (void)argc; (void)argv;
    network_id(netid, NET.passphrase);
    __builtin_memset(theirs, 0x77, 32);
    for (int i = 0; i < 3; i++) { u8 seed[32]; __builtin_memset(seed, 41 + i, 32); keypair_from_seed(&VK[i], seed); NET.v[i].host = "127.0.0.1"; copy(NET.v[i].id, VK[i].pub, 32); }
    int child[countof(ALL)], status, bad = 0;
    for (usize i = 0; i < countof(ALL); i++) {
        usleep(3000);
        if ((child[i] = fork())) continue;
        S = ALL[i];
        t0 = now_seconds(); start = now_ms() + 700; shared = mmap(0, 16384, 3, 0x1001, -1, 0);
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
