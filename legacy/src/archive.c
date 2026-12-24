// Transaction results. Validators never send them to peers, so they come from a history archive: static files over
// plain HTTP. The host is not trusted. Everything is checked against a header hash that consensus vouched for.

static u8 record[16 * 1024 * 1024];
static http_stream http;
static inflater gz;

static void hex32(char out[9], u32 v) { for (int i = 0; i < 8; i++) out[i] = "0123456789abcdef"[v >> (28 - 4 * i) & 15]; out[8] = 0; }

static bool archive_open(const network *net, const char *kind, u32 checkpoint) { // .../kind/aa/bb/cc/kind-aabbccdd.xdr.gz
    char path[200], h[9];
    usize n = 0;
    hex32(h, checkpoint);
    char dirs[] = {'/', h[0], h[1], '/', h[2], h[3], '/', h[4], h[5], '/', 0};
    const char *parts[] = {net->archive_path, "/", kind, dirs, kind, "-", h, ".xdr.gz"};
    for (usize i = 0; i < countof(parts); i++) { usize k = str_len(parts[i]); copy(path + n, parts[i], k); n += k; }
    path[n] = 0;
    if (!http_get(&http, net->archive_host, net->web_port, path, now_ms() + 120000)) return false;
    if (inflate_start(&gz, &http)) return true;
    sys_close(http.fd);
    return false;
}
static bool archive_next(reader *r) { // next record of the open file, up to 16 MiB
    u8 mark[4];
    if (!inflate_read(&gz, mark, 4)) return false;
    u32 n = load32be(mark) & 0x7fffffff;
    if (n > sizeof record || !inflate_read(&gz, record, n)) return false;
    *r = r_over(record, n);
    return true;
}
static void archive_close(void) { sys_close(http.fd); }

typedef struct { i64 fee_charged; i32 code, op_type, op_code; u8 success_hash[32]; } tx_result;
typedef enum { RESULT_OK, RESULT_NOT_PUBLISHED, RESULT_BAD } result_status;

// Reads one transaction's outcome from a ledger's results, which the caller has already checked. The results name
// accounts and assets that anyone can create, so our hash counts only where a transaction's own hash belongs.
static result_status read_result(reader set, const u8 tx_hash[32], tx_result *out) {
    reader r;
    zero(out, sizeof *out);
    if (find(set, "*Q", 'Q', tx_hash, 32, &r) != PRESENT) return RESULT_BAD;
    r_hash(&r);
    out->fee_charged = (i64)r_u64(&r);
    out->code = (i32)r_u32(&r);
    if ((out->code == 0 || out->code == -1) && r_u32(&r) >= 1) { // success or failure: per-operation results follow
        i32 outer = (i32)r_u32(&r);
        if (outer) out->op_code = outer;
        else {
            out->op_type = (i32)r_u32(&r);
            out->op_code = (i32)r_u32(&r);
            if (out->op_type == OP_INVOKE_HOST_FUNCTION && out->op_code == 0) copy(out->success_hash, r_hash(&r), 32);
        }
    }
    return r.bad ? RESULT_BAD : RESULT_OK;
}

static result_status fetch_result(const network *net, u32 ledger, const u8 header_hash[32], const u8 tx_hash[32], tx_result *out) {
    u8 h[32], want[32];
    reader r;
    bool found = false;
    if (!archive_open(net, "ledger", ledger | 63)) return RESULT_NOT_PUBLISHED;
    while (!found && archive_next(&r)) {                        // 32-byte hash | LedgerHeader | u32 0
        if (r_left(&r) < 36) break;
        sha256(h, r.p + 32, r_left(&r) - 36);
        if (!equal(h, header_hash, 32)) continue;
        ledger_value v;
        r_hash(&r); r_u32(&r); r_hash(&r);
        if (!read_value(&v, &r)) break;
        copy(want, r_hash(&r), 32);                             // txSetResultHash
        found = !r.bad;
    }
    archive_close();
    if (!found) return RESULT_BAD;
    if (!archive_open(net, "results", ledger | 63)) return RESULT_NOT_PUBLISHED;
    result_status status = RESULT_BAD;
    while (archive_next(&r)) {                                  // u32 ledger | results | u32 0
        if (r_left(&r) < 8 || r_u32(&r) != ledger) continue;
        r.end -= 4;
        sha256(h, r.p, r_left(&r));
        if (equal(h, want, 32)) status = read_result(r, tx_hash, out);
        break;
    }
    archive_close();
    return status;
}
