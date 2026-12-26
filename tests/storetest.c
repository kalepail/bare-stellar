// The store is a stranger (src/store.c). Can its file make us believe that a payment worked, or that money came, when it did not?
#include "../src/core.c"

static int failures;
static void check(bool ok, const char *what) { print(ok ? "ok    " : "FAIL  "); print(what); print("\n"); failures += !ok; }
#define WORDS(w, ...) do { const u32 v_[] = {__VA_ARGS__}; for (usize i_ = 0; i_ < countof(v_); i_++) w_u32(w, v_[i_]); } while (0)

enum { N = 7 };
static const u8 *asked;                                        // the token whose transfers are looked for
static u8 xlm[32], mine[32], theirs[32], header_hash[32], b[8192], results[2048];
static u8 before[32]; static holder me = {true, {0x33}}, other = {false, {0x44}};

// One transaction, or a fee bump around it. tells: which contract its event is from, and how much it says. worked: or it failed, and why, as core says it: -3 it had declared too little, -4 something was archived
typedef struct { const u8 *hash, *contract; u64 amount; const holder *from, *to; bool worked, bump, map; const char *name; i32 why; u32 op, type; u64 high; } act; // type: of the event, 1 is what a contract says. high: the upper half of the amount
static void event_of(writer *w, const act *a) {
    WORDS(w, 0, 1); w_raw(w, a->contract, 32); WORDS(w, a->type, 0, 4, SCV_SYMBOL); w_var(w, a->name, (u32)str_len(a->name));
    w_holder(w, a->from); w_holder(w, a->to); WORDS(w, 14); w_var(w, "native", 6);
    if (a->map) { WORDS(w, SCV_MAP, 1, 2, SCV_SYMBOL); w_var(w, "amount", 6); }
    WORDS(w, SCV_I128); w_u64(w, a->high); w_u64(w, a->amount);
    if (a->map) { WORDS(w, SCV_SYMBOL); w_var(w, "to_muxed_id", 11); WORDS(w, SCV_U64, 0, 77); }
}
static void result_of(writer *w, const act *a) {
    u8 h[32], e[512]; writer v = {.p = e, .cap = sizeof e};
    WORDS(&v, SCV_VOID, 1); event_of(&v, a); sha256(h, e, v.len);
    if (a->bump) { w_raw(w, theirs, 32); w_u64(w, 900); WORDS(w, a->worked ? 1 : (u32)-13); }
    w_raw(w, a->hash, 32); w_u64(w, 5000);
    if (a->worked) { WORDS(w, 0, 1, 0, 24, 0); w_raw(w, h, 32); } else WORDS(w, (u32)-1, 1, 0, a->op, (u32)a->why);
    WORDS(w, 0);
    if (a->bump) WORDS(w, 0);
}
// The file. told: what the consensus agreed on. shown: what the store has in it. fix: with a header that agrees with what is shown
static usize make(const act *told, const act *shown, const act *events, u32 count, bool fix) {
    static const u8 z[172]; u8 h[32];
    writer r = {.p = results, .cap = sizeof results}, w = {.p = b, .cap = sizeof b};
    for (int k = 0; k < 2; k++) {                              // first only for the hash of the true header
        r.len = 0; WORDS(&r, count); for (u32 i = 0; i < count; i++) result_of(&r, (k && fix ? shown : told) + i);
        sha256(h, results, r.len);
        w.len = 0; WORDS(&w, N, N, 1, 2, 0); w_raw(&w, z, 32);
        const usize from = w.len;
        WORDS(&w, 30); w_raw(&w, (u8[32]){0x66}, 32); w_raw(&w, z, 32); w_u64(&w, 1); WORDS(&w, 0, 3); w_u64(&w, 1000); WORDS(&w, 0); w_raw(&w, z, 32); w_var(&w, z, 64);
        w_raw(&w, h, 32); w_raw(&w, z, 32); WORDS(&w, N); w_raw(&w, z, 168); WORDS(&w, 0);
        if (!k) sha256(header_hash, b + from, w.len - from);
    }
    WORDS(&w, 0, 1); w_raw(&w, z, 32); WORDS(&w, 0, count);
    for (u32 i = 0; i < count; i++) {
        WORDS(&w, 0); result_of(&w, shown + i); WORDS(&w, 0, 4, 0, 0, 1, 0);
        // An entry that somebody else changed holds the words "our transaction worked", as they would be in a result
        WORDS(&w, 1, 1, N, 3, 0); w_raw(&w, theirs, 32); w_var(&w, "note", 4);
        u8 n[64]; writer v = {.p = n, .cap = sizeof n}; w_raw(&v, mine, 32); w_u64(&v, 1); WORDS(&v, 0, 0, 0); w_var(&w, n, (u32)v.len); WORDS(&w, 0, 0);
        WORDS(&w, 1); event_of(&w, events + i); WORDS(&w, 0, 1, 0, 1, SCV_VOID, 0, 0, 0);
    }
    if (w.bad || r.bad) die("the test's own buffers are too small");
    return w.len;
}
static tx_result t;
static int code_of(usize n) { reader did; // 0 worked, 1 failed, 9 nothing proven
    return check_ledger(r_over(b, n), N, header_hash, &did, before) != RESULT_OK || read_result(did, "*{", mine, &t) != RESULT_OK ? 9 : t.code != 0; }
static i64 total; static u32 seen;
static void add(reader e, const u8 *hash, const void *what) { move m; (void)hash; if (read_move(e, what, &m)) { total += m.in ? (i64)m.amount : -(i64)m.amount; seen++; } }
static i64 moves(usize n) {                                    // what came in minus what went out, or -1 if the file is not believed
    reader did; mover m;
    mover_of(&m, asked, &me); total = 0; seen = 0;
    return check_ledger(r_over(b, n), N, header_hash, &did, before) == RESULT_OK && each_event(did, add, &m) ? total : -1;
}

ENTRY {
    (void)argc; (void)argv;
    static const u8 network[32] = {9};
    xlm_contract(xlm, network); asked = xlm; __builtin_memset(mine, 0x55, 32); __builtin_memset(theirs, 0x77, 32);
    const act in = {mine, xlm, 1000, &other, &me, true, false, false, "transfer", -2, OP_INVOKE_HOST_FUNCTION, 1, 0};
    act failed = in, more = in, stranger = in, bumped = in, bumped_failed = in, out = in, numbered = in, coin = in, renamed = in, elsewhere = in, around = in, huge = in, system = in;
    failed.worked = false; more.amount = 9000; stranger.hash = theirs; bumped.bump = true; bumped_failed.bump = true; bumped_failed.worked = false;
    out.from = &me; out.to = &other; numbered.map = true; coin.contract = theirs; renamed.name = "approve_"; elsewhere.to = &other; around.from = &me; huge.high = 1; system.type = 0;
    usize n;

    n = make(&in, &in, &in, 1, false);
    check(code_of(n) == 0 && moves(n) == 1000, "a true file is read: it worked, and the money came");
    n = make(&failed, &failed, &in, 1, false);
    check(code_of(n) == 1 && moves(n) == 0 && !seen, "a failed payment is read as one, whatever events the file has with it");
    check(!t.too_little && !t.archived, "and not because it had declared too little, or needed something archived");
    act little = failed, gone = failed; little.why = -3; gone.why = -4;
    static const struct { u32 op; i32 from, to; } LITTLE[] = {{OP_INVOKE_HOST_FUNCTION, -3, -3}, {OP_INVOKE_HOST_FUNCTION, -5, -5}, {OP_EXTEND, -3, -2}, {OP_RESTORE, -3, -2}}; // too few instructions or bytes, or too little for the rent
    bool right = true;
    for (u32 op = 0; op <= OP_RESTORE; op++) for (i32 why = -6; why < 0; why++) {
        act a = failed; a.op = op; a.why = why; bool is = false;
        for (usize i = 0; i < countof(LITTLE); i++) is |= op == LITTLE[i].op && why >= LITTLE[i].from && why <= LITTLE[i].to;
        n = make(&a, &a, &in, 1, false);
        right &= code_of(n) == 1 && t.too_little == is && t.archived == (op == OP_INVOKE_HOST_FUNCTION && why == -4) && moves(n) == 0 && !seen;
    }
    check(right, "one that had declared too little is read as that, whatever it was, and nothing else is");
    n = make(&gone, &gone, &in, 1, false);
    check(code_of(n) == 1 && t.archived && !t.too_little && moves(n) == 0 && !seen, "and so is one that needed something archived");
    n = make(&failed, &little, &in, 1, false);
    check(code_of(n) == 9, "but not if only the store says so");
    n = make(&failed, &in, &in, 1, false);
    check(code_of(n) == 9 && moves(n) == -1, "a failure that is changed to a success is refused");
    n = make(&failed, &in, &in, 1, true);
    check(code_of(n) == 9 && moves(n) == -1, "with a header that agrees with it as well");
    n = make(&in, &in, &more, 1, false);
    check(code_of(n) == 0 && moves(n) == -1, "another amount than the result vouches for is refused");
    n = make(&bumped, &bumped, &in, 1, false);
    check(code_of(n) == 0 && moves(n) == 1000, "inside somebody else's fee bump it counts too");
    n = make(&bumped_failed, &bumped_failed, &in, 1, false);
    check(code_of(n) == 1 && moves(n) == 0, "and is a failure when that failed");
    n = make(&stranger, &stranger, &in, 1, false);
    check(code_of(n) == 9, "somebody else's success is not ours, though an entry in it holds our hash and the words for success");
    n = make(&out, &out, &out, 1, false);
    check(moves(n) == -1000, "money that leaves is counted as that");
    n = make(&numbered, &numbered, &numbered, 1, false);
    check(moves(n) == 1000, "money for an address with a number comes to the address");
    n = make(&coin, &coin, &coin, 1, false);
    check(moves(n) == 0 && !seen, "a coin of the same name from another contract is not XLM");
    asked = theirs;
    check(moves(n) == 1000, "but it counts if that contract is asked for");
    n = make(&in, &in, &in, 1, false);
    check(moves(n) == 0 && !seen, "and then XLM does not");
    asked = xlm;
    n = make(&renamed, &renamed, &renamed, 1, false);
    check(moves(n) == 0 && !seen, "nor is every event of XLM a transfer");
    n = make(&elsewhere, &elsewhere, &elsewhere, 1, false);
    check(moves(n) == 0 && !seen, "money for others is not ours");
    n = make(&around, &around, &around, 1, false);
    check(moves(n) == 0 && !seen, "nor does any come in when we pay ourselves");
    n = make(&huge, &huge, &huge, 1, false);
    check(moves(n) == 0 && !seen, "an amount that XLM cannot have is not cut to one that it can");
    n = make(&system, &system, &system, 1, false);
    check(moves(n) == 0 && !seen, "what the network says about a contract is not what the contract says");

    const act three[3] = {coin, in, out}, false_three[3] = {coin, more, out};
    n = make(three, three, three, 3, false);
    check(moves(n) == 0 && seen == 2, "three at once");
    n = make(three, three, false_three, 3, false);
    check(moves(n) == -1, "three at once, one with a false amount");

    // Whatever is changed or missing: never another outcome, and never another amount.
    n = make(&in, &in, &in, 1, false);
    int wrong = 0, believed = 0;
    for (usize i = 0; i < n; i++) wrong += code_of(i) == 1 || (moves(i) != -1 && moves(i) != 1000) || (i < n - 8 && code_of(i) != 9);
    check(!wrong, "cut off anywhere, it is refused");
    for (usize i = 0; i < n; i++) for (int bit = 0; bit < 8; bit++) {
        b[i] ^= (u8)(1 << bit);
        const int c = code_of(n); const i64 m = moves(n);
        wrong += c == 1 || (m != -1 && m != 1000); believed += c == 0;
        b[i] ^= (u8)(1 << bit);
    }
    check(!wrong && believed < (int)n * 4, "with any bit changed, it says the same or is refused");
    reader did; u8 both[32]; const u8 old[32] = {0x66};
    copy(both, header_hash, 32);
    check(check_ledger(r_over(b, n), N, both, &did, both) == RESULT_OK && equal(both, old, 32), "it says which ledger came before");
    b[4 * 5 + 32 + 4] ^= 1; copy(both, header_hash, 32);
    check(check_ledger(r_over(b, n), N, both, &did, both) == RESULT_BAD && equal(both, header_hash, 32), "but not when it lies about that");
    b[4 * 5 + 32 + 4] ^= 1;
    check(check_ledger(r_over(b, n), N + 1, header_hash, &did, before) == RESULT_BAD, "another ledger's file is refused");
    print(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
