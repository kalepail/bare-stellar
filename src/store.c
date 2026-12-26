// What a ledger did. Validators never tell their peers, so it comes from the store: a public one, with a file for each ledger about
// 8 seconds after it closed, over plain HTTP. Nobody has to trust it. The next ledger's transaction set names the hash of this one's
// header, enough validators have signed that set, the header has the hash of all results, and a call's result has the hash of what
// it returned and of its events. What else is in the file, like what became of each entry, is only what the store says.

static u8 file[16 * 1024 * 1024];                              // a ledger, unpacked. The largest seen on mainnet has 3.6 MB
static http_stream http;

typedef enum { RESULT_OK, RESULT_NOT_PUBLISHED, RESULT_NOT_READ, RESULT_BAD } result_status; // not read: no answer, or half a file

// Checks a ledger against the hash of its header. did: a counted list of '{', whose results are the ones that consensus agreed on.
// before: the hash of the header before it, which makes that one as good as this one.
static result_status check_ledger(reader r, u32 ledger, const u8 header_hash[32], reader *did, u8 before[32]) {
    u8 h[32]; ledger_value v; sha256_ctx s;
    if (r_u32(&r) != ledger || r_u32(&r) != ledger || r_u32(&r) != 1 || r_u32(&r) != 2) return RESULT_BAD; // from, to, how many, which form
    walk(&r, "!h");
    const u8 *header = r.p;
    r_u32(&r);
    const u8 *previous = r_hash(&r);
    if (!read_value(&v, &r)) return RESULT_BAD;
    const u8 *want = r_hash(&r);                               // txSetResultHash
    r_raw(&r, 204); walk(&r, "|");
    if (r.bad) return RESULT_BAD;
    sha256(h, header, (usize)(r.p - header));
    if (!equal(h, header_hash, 32)) return RESULT_BAD;
    copy(before, previous, 32);                                // not earlier: it can be the same place as header_hash
    walk(&r, "zW");
    did->p = r.p;
    u32 count = r_u32(&r);
    if (r.bad) return RESULT_BAD;
    sha256_init(&s); sha256_update(&s, did->p, 4);
    while (count-- && !r.bad) {
        walk(&r, "z");
        const u8 *result = r.p;
        walk(&r, "Q"); sha256_update(&s, result, (usize)(r.p - result));
        walk(&r, "*;>*;");
    }
    sha256_final(&s, h);
    did->end = r.p; did->bad = false;
    return r.bad || !equal(h, want, 32) ? RESULT_BAD : RESULT_OK;
}
static usize digits(char *out, u32 v) { usize n = 1; for (u32 x = v; x /= 10; ) n++; for (usize i = n; i--; v /= 10) out[i] = (char)('0' + v % 10); return n; }
static result_status fetch_ledger(const network *net, u32 ledger, const u8 header_hash[32], reader *did, u8 before[32]) {
    char path[200];
    const u32 folder = ledger / 64000 * 64000;                 // .../FF9E57FF--6400000-6463999/FF9E0784--6420603.xdr.zst
    usize n = str_len(net->store_path);
    copy(path, net->store_path, n);
    for (int i = 0; i < 2; i++) {
        for (int k = 28; k >= 0; k -= 4) path[n++] = "0123456789ABCDEF"[~(i ? ledger : folder) >> k & 15];
        copy(path + n, "--", 2); n += 2; n += digits(path + n, i ? ledger : folder);
        if (!i) { path[n++] = '-'; n += digits(path + n, folder + 63999); path[n++] = '/'; }
    }
    copy(path + n, ".xdr.zst", 9);
    const int status = http_get(&http, net->store_host, net->web_port, path, now_ms() + 20000);
    if (status != 200) return status == 404 ? RESULT_NOT_PUBLISHED : RESULT_NOT_READ;
    const i64 size = zstd_read(&http, file, sizeof file);
    sys_close(http.fd);
    return size < 0 ? RESULT_NOT_READ : check_ledger(r_over(file, (usize)size), ledger, header_hash, did, before);
}

// One transaction's outcome. What a ledger did names accounts and assets that anyone can create, so our hash counts only where a
// transaction's own hash belongs.
typedef struct { i64 fee_charged; i32 code; bool too_little, archived; u8 success_hash[32]; } tx_result; // too_little: it needed more than it had declared, or more rent than it had offered. If it was one contract call, also success_hash if it worked, and archived if it needed something that is
static result_status read_result(reader did, const char *shape, const u8 hash[32], tx_result *out) {
    reader r;
    zero(out, sizeof *out);
    if (find(did, shape, 'Q', hash, 32, &r) != PRESENT) return RESULT_BAD;
    r_hash(&r);
    out->fee_charged = (i64)r_u64(&r);
    out->code = (i32)r_u32(&r);
    if ((!out->code || out->code == -1) && r_u32(&r) == 1 && !r_u32(&r)) {
        const u32 op = r_u32(&r); const i32 how = (i32)r_u32(&r); const bool call = op == OP_INVOKE_HOST_FUNCTION;
        if (call && !out->code && !how) copy(out->success_hash, r_hash(&r), 32);
        out->too_little = out->code && (call ? how == -3 || how == -5 : (op == OP_EXTEND || op == OP_RESTORE) && (how == -2 || how == -3));
        out->archived = out->code && call && how == -4;
    }
    return r.bad ? RESULT_BAD : RESULT_OK;
}

// Goes through the events of the contract calls that worked, if they are the ones that the result vouches for. each() gets one event
// '<' and the hash of its transaction. False if the file has others, or a form this program does not know.
static bool each_event(reader did, void (*each)(reader event, const u8 *tx_hash, const void *what), const void *what) {
    for (u32 n = r_u32(&did); n--; ) {
        walk(&did, "z");
        const u8 *hash = did.p;
        reader r = did, whole = did; tx_result t;
        walk(&r, "Q"); whole.end = r.p;
        if (load32be(hash + 40) == 1) hash += 44;              // a fee bump that worked: the call is in the transaction inside it
        if (read_result(whole, "Q", hash, &t) != RESULT_OK) return false;
        const u8 none[32] = {0};
        if (!equal(t.success_hash, none, 32)) {
            u8 h[32]; sha256_ctx s; reader events = r;
            walk(&events, "*;");
            if (r_u32(&events) != 4) return false;
            walk(&events, "z*;");
            if (r_u32(&events) != 1) return false;
            walk(&events, "z*;");
            r = events; walk(&r, "*<"); events.end = r.p;
            walk(&r, "*;");
            if (r_u32(&r) != 1) return false;
            walk(&r, "_");
            if (r_u32(&r) != 1) return false;
            const u8 *value = r.p;
            walk(&r, "V");
            if (r.bad) return false;
            sha256_init(&s); sha256_update(&s, value, (usize)(r.p - value)); sha256_update(&s, events.p, r_left(&events)); sha256_final(&s, h);
            if (!equal(h, t.success_hash, 32)) return false;
            for (u32 k = r_u32(&events); k--; ) { reader e = events; walk(&events, "<"); e.end = events.p; each(e, hash, what); }
        }
        walk(&did, "Q*;>*;");
    }
    return !did.bad;
}

// Whether an event is XLM, or another of Stellar's assets, that went to or from an address.
typedef struct { u8 token[32], address[44]; usize size; } mover;  // the address as an event has it
typedef struct { bool in; u64 amount; const u8 *other; } move;
static void mover_of(mover *m, const u8 token[32], const holder *who) {
    writer w = {.p = m->address, .cap = sizeof m->address};
    copy(m->token, token, 32); w_holder(&w, who); m->size = w.len;
}
static bool read_move(reader e, const mover *m, move *out) {   // no extension | contract | an ordinary event | first form | what, from, to, asset | how much
    const u8 *side[3]; u32 n;
    walk(&e, "z");
    if (r_u32(&e) != 1 || !equal(r_hash(&e), m->token, 32) || r_u32(&e) != 1 || r_u32(&e) || r_u32(&e) != 4 || r_u32(&e) != SCV_SYMBOL) return false;
    const u8 *name = r_var(&e, &n, 32);
    if (!name || n != 8 || !equal(name, "transfer", 8)) return false;
    side[0] = e.p; walk(&e, "V"); side[1] = e.p; walk(&e, "V"); side[2] = e.p; walk(&e, "V");
    bool ours[2];
    for (int i = 0; i < 2; i++) ours[i] = !e.bad && (usize)(side[i + 1] - side[i]) == m->size && equal(side[i], m->address, m->size);
    u32 kind = r_u32(&e);
    if (kind == SCV_MAP) { r_raw(&e, 8); walk(&e, "V"); kind = r_u32(&e); } // with a number for the receiver: a map, in which the amount is first
    if (kind != SCV_I128 || r_u64(&e)) return false;
    *out = (move){ours[1], r_u64(&e), side[!ours[1]]};
    return !e.bad && ours[0] != ours[1];
}
