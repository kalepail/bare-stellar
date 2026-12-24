// XDR (RFC 4506), the byte format of everything in Stellar: big-endian, every field padded to 4 bytes.
// Errors stick: after the first bad read or full buffer everything returns zero, so callers check once at the end.

typedef struct { u8 *p; usize len, cap; bool bad; } writer;
typedef struct { const u8 *p, *end; bool bad; } reader;

static void w_raw(writer *w, const void *p, usize n) {
    if (w->bad || n > w->cap - w->len) { w->bad = true; return; }
    copy(w->p + w->len, p, n);
    w->len += n;
}
static void w_u32(writer *w, u32 v) { u8 b[4]; store32be(b, v); w_raw(w, b, 4); }
static void w_u64(writer *w, u64 v) { u8 b[8]; store64be(b, v); w_raw(w, b, 8); }
static void w_opaque(writer *w, const void *p, usize n) { static const u8 pad[4]; w_raw(w, p, n); w_raw(w, pad, -n & 3); }
static void w_var(writer *w, const void *p, usize n) { w_u32(w, (u32)n); w_opaque(w, p, n); }

static reader r_over(const void *p, usize n) { return (reader){p, (const u8 *)p + n, false}; }
static usize r_left(const reader *r) { return (usize)(r->end - r->p); }
static const u8 *r_raw(reader *r, usize n) { // null when it does not fit
    if (r->bad || n > r_left(r)) { r->bad = true; return null; }
    const u8 *p = r->p;
    r->p += n;
    return p;
}
static u32 r_u32(reader *r) { const u8 *p = r_raw(r, 4); return p ? load32be(p) : 0; }
static u64 r_u64(reader *r) { const u8 *p = r_raw(r, 8); return p ? load64be(p) : 0; }
static const u8 *r_opaque(reader *r, usize n) { // padding must be zero, so each value has one encoding
    const u8 *p = r_raw(r, n), *pad = r_raw(r, -n & 3);
    for (usize i = 0; pad && i < (-n & 3); i++) if (pad[i]) r->bad = true;
    return r->bad ? null : p;
}
static const u8 *r_var(reader *r, u32 *n, u32 max) {
    *n = r_u32(r);
    if (*n > max) r->bad = true;
    const u8 *p = r_opaque(r, *n);
    if (r->bad) *n = 0;
    return p;
}
static const u8 *r_hash(reader *r) { static const u8 none[32]; const u8 *p = r_raw(r, 32); return p ? p : none; } // never null
static u32 r_count(reader *r, usize min_size) { // an array length that could really fit in what is left
    u32 n = r_u32(r);
    if (min_size && n > r_left(r) / min_size) r->bad = true;
    return r->bad ? 0 : n;
}
