// Deciding for ourselves that a ledger is final. See spec/02-overlay-transactions.md.
// A slot is final once enough validators we chose have signed the same EXTERNALIZE. The peers that relay those
// statements can hold them back but cannot forge them.

typedef struct { const char *host; u8 id[32]; } validator;
typedef struct {
    const char *passphrase, *store_host, *store_path; // the store: see store.c
    u16 port, web_port; u32 threshold, count; validator v[PEERS_MAX];
} network;

static const network TESTNET = {
    "Test SDF Network ; September 2015",
    "aws-public-blockchain.s3.us-east-2.amazonaws.com", "/v1.1/stellar/ledgers/testnet/2025-12-18/", 11625, 80, 2, 3, {
        {"core-testnet1.stellar.org", {0xd5, 0x72, 0x69, 0xd9, 0x62, 0x50, 0xf7, 0x49, 0x6d, 0x07, 0x9b, 0xe2, 0xe8, 0x35, 0x12, 0x36,
                                       0xef, 0xff, 0xe8, 0xd3, 0x9c, 0x2e, 0x06, 0xbf, 0xab, 0xb1, 0x42, 0x1f, 0x17, 0xfc, 0x67, 0x1c}},
        {"core-testnet2.stellar.org", {0xa8, 0x24, 0xcd, 0x18, 0xbc, 0x9d, 0x75, 0x06, 0x4d, 0x29, 0x9a, 0x5b, 0x5b, 0xac, 0xa4, 0x3b,
                                       0xc3, 0xaa, 0x2f, 0x32, 0x69, 0x38, 0x15, 0x3d, 0x8c, 0x2f, 0x9b, 0xb5, 0xcb, 0x6d, 0xf0, 0x33}},
        {"core-testnet3.stellar.org", {0xb5, 0x5d, 0x10, 0xb2, 0xbb, 0x7d, 0x28, 0x4e, 0xd5, 0xc0, 0x3a, 0x47, 0xa5, 0xe1, 0xb5, 0x90,
                                       0xc9, 0x0f, 0x57, 0x83, 0x55, 0x47, 0x1c, 0xc4, 0x50, 0x7b, 0xbe, 0x82, 0x04, 0xd2, 0x3c, 0x8b}},
    }};

typedef struct {
    u64 slot, close_time;
    u8 tx_set[32];
    bool empty;                // validators agreed to apply nothing in this ledger
    u8 previous[32];           // only when empty: hash of the ledger header before this one
} ledger_value;

typedef struct { u64 final, slot[PEERS_MAX]; u8 vote[PEERS_MAX][32]; } slot_votes; // each validator's newest vote, and the newest ledger that enough of them agree on
typedef struct { const network *net; u8 id[32]; u64 latest; slot_votes slots[64]; } observer;
enum { CLOCK_SLACK = 3600 }; // votes from another time are refused: testnet starts over now and then, and old votes stay validly signed

static void observer_init(observer *o, const network *net) { zero(o, sizeof *o); o->net = net; network_id(o->id, net->passphrase); }

static bool read_value(ledger_value *v, reader *r) {
    copy(v->tx_set, r_hash(r), 32);
    v->close_time = r_u64(r);
    u32 len, upgrades = r_count(r, 4);
    if (upgrades > 6) return false;
    while (upgrades--) r_var(r, &len, 128);
    u32 kind = r_u32(r);
    v->empty = kind == 2 || kind == 4;
    if (kind == 3 || kind == 4) r_u64(r);                          // close time in milliseconds
    if (v->empty) { r_hash(r); copy(v->previous, r_hash(r), 32); r_u32(r); } // the first hash is the set that was dropped, never applied
    else if (kind != 1 && kind != 3) return false;
    r_u32(r); r_hash(r); r_var(r, &len, 64);                       // who proposed it
    return !r->bad;
}

// Feeds one SCP message. True exactly once per slot, at the moment it becomes final.
static bool observe(observer *o, reader m, u64 now, ledger_value *v) {
    static u8 signed_bytes[36 + 8192];
    const u8 *statement = m.p;
    usize total = r_left(&m);
    if (total < 68 || total - 68 > sizeof signed_bytes - 36) return false;
    u32 key_type = r_u32(&m), len, who = 0;
    const u8 *node = r_hash(&m);
    v->slot = r_u64(&m);
    if (key_type != 0 || r_u32(&m) != 2) return false;             // only EXTERNALIZE matters here
    while (who < o->net->count && !equal(node, o->net->v[who].id, 32)) who++;
    if (who == o->net->count) return false;

    slot_votes *s = &o->slots[v->slot % countof(o->slots)];
    if (v->slot <= s->slot[who] || v->slot <= s->final) return false; // a vote replaces only the same validator's older ones
    u32 counter = r_u32(&m);
    const u8 *value = r_var(&m, &len, 4096);
    u32 high = r_u32(&m);
    r_hash(&m);
    usize statement_len = (usize)(m.p - statement);
    u32 sig_len;
    reader inside = r_over(value, len);
    const u8 *sig = r_var(&m, &sig_len, 64);
    if (m.bad || r_left(&m) || sig_len != 64 || counter == 0 || high < counter || !read_value(v, &inside) || r_left(&inside)) return false;
    if (v->close_time + CLOCK_SLACK < now || v->close_time > now + CLOCK_SLACK) return false;

    copy(signed_bytes, o->id, 32);
    store32be(signed_bytes + 32, 1);
    copy(signed_bytes + 36, statement, statement_len);
    if (!ed25519_verify(sig, node, signed_bytes, 36 + statement_len)) return false;

    s->slot[who] = v->slot;
    sha256(s->vote[who], value, len);
    u32 agree = 0;
    for (u32 i = 0; i < o->net->count; i++) agree += s->slot[i] == v->slot && equal(s->vote[i], s->vote[who], 32);
    if (agree < o->net->threshold) return false;
    s->final = v->slot;
    if (v->slot > o->latest) o->latest = v->slot;
    return true;
}
static bool is_final(const observer *o, u64 slot) { return o->slots[slot % countof(o->slots)].final == slot; }
