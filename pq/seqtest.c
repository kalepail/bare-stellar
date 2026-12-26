// Can a repeated command be applied twice? Nothing here is real except pick(), the rule that chooses sequence numbers.
// Around it: an account, ledgers that close, one person who keeps repeating the same command, another computer that uses
// the same key for other things, and an adversary who holds every signed transaction and submits any of them at any time.
#define TESTING
#include "../pq/pq.c"
#include "../pq/keyfile.c"
static const char *file_of[2];                                 // two key files whose secrets differ in one bit

static bool funds(transaction *t, const u8 net[32], const tx_params *p, const keypair *k, const holder *to, i64 n) {
    static wallet m; static request x; static token xlm; const holder me = account_of(p->source);
    m.owner = file_of[0]; token_xlm(&xlm, net);
    return payment_of(&x, &xlm, &m, &me, to, null, n) && tx_fund(t, net, p, k, &x);
}
static u64 state = 88172645463325252ull;
static u32 below(u32 n) { state ^= state << 13; state ^= state >> 7; state ^= state << 17; return (u32)((state >> 20) % n); }
typedef struct { i64 seq; u32 max_ledger, request; u64 made; } attempt;
enum { START = 6402700, LEDGERS = 40, MINE = 1 };

// Is a repeated payment recognized, in another window and with another number? And is no other payment taken for it?
static bool request_of(u8 out[32], u32 window, u32 step, u8 to_key, i64 amount, bool to_contract, u32 doubled, bool restore) {
    static transaction t;
    u8 net[32], seed[32];
    keypair k;
    holder to = {to_contract, {to_key}};
    network_id(net, "test"); __builtin_memset(seed, 1, 32); keypair_from_seed(&k, seed);
    tx_params p = {.seq = ((i64)(window * WINDOW + WINDOW - 1) << 32) + 1 + step, .max_ledger = (window + 1) * WINDOW, .inclusion_fee = 100, .doubled = doubled, .restore = restore};
    copy(p.source, k.pub, 32);
    bool built = to_contract ? funds(&t, net, &p, &k, &to, amount) : tx_pay(&t, net, &p, &k, to.key, amount);
    request_hash(out, r_over(tx_envelope(&t), tx_size(&t)));
    return built;
}
static bool recognizes(void) {
    u8 a[32], b[32];
    bool ok = true;
    for (int kind = 0; kind < 2; kind++) for (u32 i = 0; i < 50; i++) {
        u32 window = 800000 + below(1000);
        i64 amount = below(3) ? 1 + below(1u << 31) : window * WINDOW + WINDOW; // sometimes the same number as the last ledger
        ok &= request_of(a, window, 0, 5, amount, kind, 0, false) && request_of(b, window + below(9), below(9), 5, amount, kind, below(4), below(2)) && equal(a, b, 32);
        ok &= request_of(b, window, 0, 5, amount + 1, kind, 0, false) && !equal(a, b, 32);
        ok &= request_of(b, window, 0, 6, amount, kind, 0, false) && !equal(a, b, 32);
        ok &= request_of(b, window, 0, 5, amount, !kind, 0, false) && !equal(a, b, 32);
    }
    // Renewals: what is in them says for how long, and only the list of entries says of what.
    static wallet m; static transaction t; renewal of[4] = {{&m, {0}, 30, false}, {&m, {0}, 31, false}, {&m, {0}, 30, true}, {&m, {0}, 0, false}}; u8 h[4][32], net[32] = {0};
    keypair k; const u8 seed[32] = {1}; keypair_from_seed(&k, seed); wallet_of(&m, net, file_of[0], null);
    for (u32 round = 0; round < 2; round++) for (int i = 0; i < 4; i++) {
        tx_params p = {.seq = 1 + round, .max_ledger = 8 + round * 8}; copy(p.source, k.pub, 32);
        ok &= tx_keep(&t, net, &p, &k, &of[i]); request_hash(a, r_over(tx_envelope(&t), tx_size(&t)));
        if (round) ok &= equal(a, h[i], 32); else { copy(h[i], a, 32); for (int j = 0; j < i; j++) ok &= !equal(a, h[j], 32); }
    }
    return ok;
}
// Of several that asked for the same, because one had declared too little, the newest counts, in whatever order their ledgers came.
static bool newest(void) {
    static client c; static transaction t; u8 h[32]; bool ok = true;
    u8 net[32], seed[32] = {1}; keypair k; tx_params p = {.seq = 1, .max_ledger = 8}; permission by = {{1}, {2}, false};
    network_id(net, "test"); keypair_from_seed(&k, seed); copy(p.source, k.pub, 32); tx_pay(&t, net, &p, &k, seed, 5); request_hash(h, r_over(tx_envelope(&t), tx_size(&t)));
    for (int i = 0; i < 2000; i++) {
        u64 best = 0, since = below(2) ? below(12) : 0;
        c.owns = (int)below(WINDOW + 1);
        for (int n = 0; n < c.owns; n++) {
            const bool same = below(2); const u64 ledger = 1 + (u64)(5 * n + i) % WINDOW;
            c.own[n] = (own_tx){.ledger = ledger, .delivers = same}; if (same) copy(c.own[n].request, h, 32);
            if (same && ledger > since && ledger > best) best = ledger;
        }
        for (int with = 0; with < 2; with++) { const own_tx *o = same_request(&c, &t, with ? &by : null, since); ok &= best ? o && o->ledger == best : !o; }
    }
    return ok;
}

// What a wallet signs is good without the transaction around it. Is it the same whenever, and from whomever, the
// same thing is asked for in one window, another one for anything else, and found in whatever somebody makes of it?
static reader lent(transaction *t, permission *by, u8 sender, u32 window, u32 step, u8 to_key, i64 amount) {
    static wallet m; static request x; static token xlm;
    u8 net[32], seed[32];
    keypair k;
    holder to = {false, {to_key}};
    network_id(net, "test"); token_xlm(&xlm, net); __builtin_memset(seed, 1, 32); seed[0] = sender; keypair_from_seed(&k, seed);
    tx_params p = {.seq = ((i64)(window * WINDOW + WINDOW - 1) << 32) + 1 + step, .max_ledger = (window + 1) * WINDOW, .inclusion_fee = 100};
    copy(p.source, k.pub, 32);
    wallet_of(&m, net, file_of[0], null);
    if (amount ? !payment_of(&x, &xlm, &m, &m.at, &to, null, amount) : !keys_of(&x, &m, &to.key, 1)) return (reader){0};   // 0: another key for the wallet, instead of a payment
    *by = x.by;
    if (!tx_ask(t, net, &p, &k, &x)) return (reader){0};
    return r_over(tx_envelope(t), tx_size(t));
}
static bool lends(void) {
    static transaction t, other;
    static u8 changed[TX_CAP];
    permission by, by2;
    bool ok = true;
    {                                                              // nobody can work the number out without the owner's secret
        static wallet m; u8 net[32] = {0};
        static request x; static token xlm; const holder from = {true, {4}}, to = {false, {5}};
        token_xlm(&xlm, net);
        for (int i = 0; i < 2; i++) { wallet_of(&m, net, file_of[i], null); ok &= payment_of(&x, &xlm, &m, &from, &to, null, 5); *(i ? &by2 : &by) = x.by; }
        ok &= !equal(by.request, by2.request, 32);
    }
    for (u32 i = 0; i < 6; i++) {
        u32 window = 800000 + below(1000), end = (window + 1) * WINDOW;
        i64 amount = i % 3 ? 1 + below(1u << 31) : 0;
        reader e = lent(&t, &by, 1, window, 0, 5, amount), at;
        ok &= e.p && deliveries(e, "T", &by, end) == 1 && !deliveries(e, "T", &by, end - WINDOW) && !deliveries(e, "T", &by, end + WINDOW);
        ok &= deliveries(lent(&other, &by2, (u8)(2 + below(200)), window, 1 + below(9), 5, amount), "T", &by, end) == 1;    // from another account, with another number
        ok &= !deliveries(lent(&other, &by2, 1, window, 0, 5, amount + 1), "T", &by, end);
        ok &= deliveries(lent(&other, &by2, 1, window, 0, 6, amount), "T", &by, end) == !amount;                           // but of two changes of keys only one can count
        ok &= !deliveries(lent(&other, &by2, 1, window + 1, 0, 5, amount), "T", &by, end) && deliveries(r_over(tx_envelope(&other), tx_size(&other)), "T", &by, end + WINDOW) == 1;
        // It ends with the last ledger that the transaction is good for, so before anything made for the next window begins.
        u8 start[40] = {0, 0, 0, 2, 0, 0, 0, 1};
        copy(start + 8, by.wallet, 32);
        ok &= find(e, "T", 'C', start, sizeof start, &at) == PRESENT && load32be(at.p + 48) == end - 1;
        // The other form the network takes with the same signature: a 3, and at the end a list of others who sign too.
        writer w = {.p = changed, .cap = sizeof changed};
        w_raw(&w, e.p, (usize)(at.p - e.p)); w_u32(&w, 3); w_raw(&w, at.p + 4, r_left(&at) - 4); w_u32(&w, 0); w_raw(&w, at.end, (usize)(e.end - at.end));
        ok &= deliveries(r_over(changed, w.len), "T", &by, end) == 1;
    }
    return ok;
}
// The same game as below, against an adversary who sends the permissions by themselves. All they need is a ledger in which one is
// good. The client sees who sent what in the last WINDOW ledgers, and does nothing more once it sees one of its own.
static bool lending(void) {
    permission by = {{1}, {2}};
    u64 twice = 0, late_twice = 0, paid = 0, tries = 0, worlds = 300000;
    for (u64 world = 0; world < worlds; world++) {
        struct { u64 number; u32 last; } open[64]; int opens = 0;
        u64 used[64]; int uses = 0;
        bool sent[LEDGERS] = {0};
        bool careful = below(3) != 0;                              // repeats while it can still see everything since the last try
        u64 tried = 0; bool stopped = false;
        for (u64 closed = START + 8 + below(8); closed < START + LEDGERS - 1; closed++) {
            u64 made = closed - (below(4) ? 0 : below(3));         // a client can be a little behind
            if (!stopped && below(3) == 0 && (!tried || made > tried + 8 ? !tried || !careful : true)) {
                for (u64 l = made - WINDOW + 1; l <= made; l++) stopped |= sent[l - START];
                if (!stopped) {
                    tx_params p = {.by = &by};
                    pick(&p, made, null, 0);
                    open[opens].number = permission_number(&by, p.max_ledger); open[opens++].last = p.max_ledger - 1;
                    tried = made; tries++;
                }
            }
            u64 next = closed + 1;
            if (!opens || below(3)) continue;
            int i = (int)below((u32)opens);
            bool fresh = next <= open[i].last;                     // the host's two rules: not expired, and never used
            for (int k = 0; k < uses; k++) fresh &= used[k] != open[i].number;
            sent[next - START] = true;                             // a failed one is in the ledger too
            if (fresh) used[uses++] = open[i].number;
        }
        paid += uses != 0;
        if (careful) twice += uses > 1; else late_twice += uses > 1;
    }
    print_u64(worlds); print(" worlds with a wallet, "); print_u64(tries); print(" tries, "); print_u64(paid); print(" paid\n");
    print("paid twice when repeated within 8 ledgers: "); print_u64(twice); print("\npaid twice when repeated much later: "); print_u64(late_twice); print(" (possible, so look at the wallet first)\n");
    return !twice && late_twice;
}

ENTRY {
    (void)argc;
    { u8 seed[32]; __builtin_memset(seed, 1, 32); file_of[0] = key_file(argv[0], seed); seed[7] ^= 1; file_of[1] = key_file(argv[0], seed); }
    if (!lends()) { print("what a wallet signs is not the same, or not recognized\nFAILED\n"); return 1; }
    if (!lending()) { print("FAILED\n"); return 1; }
    if (!recognizes() || !newest()) { print("a repeated payment is not told from another one\nFAILED\n"); return 1; }
    u64 worlds = 300000, sent_twice = 0, repeats = 0, applied = 0, recognized = 0, late_twice = 0, stale = 0;
    for (u64 world = 0; world < worlds; world++) {
        static attempt open[400]; int opens = 0;
        own_tx seen[LEDGERS]; bool any[LEDGERS] = {0}; // what each ledger shows of the account
        i64 account = below(4) ? (i64)(START - 1 - below(5000)) << 32 | below(9) : (i64)(START - 1) << 32;
        u64 first = 0; u32 done = 0, others = 100, span = below(3) ? 8 : 30; // most repeat within 8 ledgers, some much later
        for (u64 closed = START + 8; closed < START + LEDGERS - 1; closed++) {
            for (int tries = (int)below(4); tries--; ) {
                u32 request = below(3) ? MINE : others++;
                u64 made = closed - (below(4) ? 0 : below(3));     // a client can be a little behind
                if (request == MINE && first && closed > first + span) continue;
                own_tx own[WINDOW]; int owns = 0; bool before = false;
                for (u64 l = made - WINDOW + 1; l <= made; l++) if (any[l - START]) { own[owns] = seen[l - START]; before |= own[owns++].request[0] == MINE && request == MINE; }
                if (request == MINE) { repeats += first != 0; if (!first) first = made; }
                if (before) { recognized++; continue; }
                tx_params p;
                pick(&p, made, own, owns);
                stale += made != closed;
                if (opens < 400) open[opens++] = (attempt){p.seq, p.max_ledger, request, made};
            }
            u64 next = closed + 1;
            for (int k = (int)below(3); k-- && opens; ) {          // the adversary's turn, up to twice per ledger
                attempt a = open[below((u32)opens)];
                if (a.max_ledger <= next || a.seq <= account) continue; // core's two rules: isTooLate and isBadSeq
                account = a.seq; applied++;
                if (a.request == MINE) done++;
                if (!any[next - START] || below(2)) seen[next - START] = (own_tx){.ledger = next, .seq = a.seq, .request = {(u8)(a.request == MINE)}};
                any[next - START] = true;
            }
        }
        if (span == 8) sent_twice += done > 1; else late_twice += done > 1;
    }
    print_u64(worlds); print(" worlds, "); print_u64(repeats); print(" repeats, "); print_u64(stale); print(" with an old view, "); print_u64(recognized); print(" recognized, "); print_u64(applied); print(" applied\n");
    print("applied twice when repeated within 8 ledgers: "); print_u64(sent_twice); print("\napplied twice when repeated much later: "); print_u64(late_twice); print(" (possible: by then it is a new payment)\n");
    print(sent_twice || !late_twice ? "FAILED\n" : "all passed\n");
    return sent_twice || !late_twice;
}
