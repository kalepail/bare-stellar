// Zstandard (RFC 8878): one frame, from an HTTP stream into one buffer. What came out is the window, so none is kept beside it.
// The bytes are a stranger's: every length is checked before it is used, and the output ends where the buffer does. The frame's
// own checksum is not looked at, because what is used of the output is checked by its SHA-256.

enum { ZSTD_BLOCK = 128 * 1024 };                              // no block is larger, packed or unpacked
typedef struct { u8 symbol, bits; u16 next; } cell;            // of a decoding table: what it means, and where the next bits lead
typedef struct { int log; cell at[512]; } fse;                 // log < 0: there is none
typedef struct {
    fse lengths, offsets, matches, weights;
    int depth; cell letters[2048];                             // Huffman codes of at most 11 bits. depth 0: there are none
    u32 recent[3];                                             // offsets that can be named by their number
    u8 in[ZSTD_BLOCK], literals[ZSTD_BLOCK];
} unzstd;

typedef struct { const u8 *p; i64 size, left; } backward;      // bits that are read from the end to the start. left < 0: past it, which reads zeros
static bool back_open(backward *b, const u8 *p, usize n) {     // the last byte's highest 1 says where the bits end
    if (!n || !p[n - 1]) return false;
    *b = (backward){p, (i64)n, (i64)n * 8 - 1 - (__builtin_clz(p[n - 1]) - 24)};
    return true;
}
static u32 back_look(const backward *b, int n) {               // the next n <= 32 bits
    i64 at = b->left - n, from = at >> 3;
    u64 v = 0;
    for (int i = 0; i < 5; i++) if (from + i >= 0 && from + i < b->size) v |= (u64)b->p[from + i] << 8 * i;
    return (u32)(v >> (at & 7) & (((u64)1 << n) - 1));
}
static u32 back_bits(backward *b, int n) { u32 v = back_look(b, n); b->left -= n; return v; }

static bool fse_build(fse *t, const i16 *count, int symbols, int log) { // count: how many of the 1 << log cells each has. -1: one, at the end
    const u32 size = 1u << log;
    u32 end = size, at = 0;
    u16 next[256];
    for (int s = 0; s < symbols; s++) if (count[s] < 0) { t->at[--end].symbol = (u8)s; next[s] = 1; }
    for (int s = 0; s < symbols; s++) if (count[s] > 0) {
        next[s] = (u16)count[s];
        for (int i = 0; i < count[s]; i++) {
            t->at[at].symbol = (u8)s;
            do at = (at + (size >> 1) + (size >> 3) + 3) & (size - 1); while (at >= end);
        }
    }
    for (u32 i = 0; i < size; i++) {
        u32 x = next[t->at[i].symbol]++;
        int bits = log - (31 - __builtin_clz(x));
        t->at[i].bits = (u8)bits; t->at[i].next = (u16)((x << bits) - size);
    }
    t->log = log;
    return at == 0;
}
static usize fse_read(fse *t, const u8 *p, usize n, int max_log, int max_symbols) { // the bytes it took, 0 if it makes no sense
    usize at = 4;
    i16 count[256];
    int symbols = 0, log = n ? (p[0] & 15) + 5 : 99;
    if (log > max_log) return 0;
    #define LOOK(k) ({ u32 v = 0; for (usize i = 0; i < 4 && at / 8 + i < n; i++) v |= (u32)p[at / 8 + i] << 8 * i; v >> at % 8 & ((1u << (k)) - 1); })
    for (i32 left = 1 << log; left > 0; ) {                    // cells not given out yet
        if (symbols >= max_symbols) return 0;
        int k = 32 - __builtin_clz((u32)left + 1);             // enough bits for a number up to left + 1. The smallest ones take one less
        u32 v = LOOK(k), low = v & ((1u << (k - 1)) - 1), spare = (1u << k) - 2 - (u32)left;
        if (low < spare) { v = low; k--; } else if (v != low) v -= spare;
        at += (usize)k;
        const i16 c = count[symbols++] = (i16)((i32)v - 1);
        left -= c < 0 ? 1 : c;
        if (left < 0) return 0;
        for (u32 more = c ? 0 : 3; more == 3; ) {              // after a zero: how many more zeros
            more = LOOK(2); at += 2;
            if (symbols + (int)more > max_symbols) return 0;
            for (u32 i = 0; i < more; i++) count[symbols++] = 0;
        }
    }
    #undef LOOK
    at = (at + 7) / 8;
    return at <= n && fse_build(t, count, symbols, log) ? at : 0;
}

static usize letters_read(unzstd *z, const u8 *p, usize n) {   // the Huffman table: a weight for every byte value but the last. 0 if it makes no sense
    u8 w[256];
    usize count = 0, used, at = 0;
    u32 sum = 0;
    z->depth = 0;
    if (!n) return 0;
    if (p[0] >= 128) {                                         // four bits each
        count = p[0] - 127u; used = 1 + (count + 1) / 2;
        if (used > n) return 0;
        for (usize i = 0; i < count; i++) w[i] = i % 2 ? p[1 + i / 2] & 15 : p[1 + i / 2] >> 4;
    } else {
        used = 1u + p[0];
        usize t = used > n ? 0 : fse_read(&z->weights, p + 1, p[0], 6, 256);
        backward b;
        if (!t || !back_open(&b, p + 1 + t, p[0] - t)) return 0;
        const fse *f = &z->weights;
        u32 state[2] = {back_bits(&b, f->log), 0};             // two states take turns
        state[1] = back_bits(&b, f->log);
        for (int i = 0; ; i ^= 1) {
            if (count > 253) return 0;
            const cell c = f->at[state[i]];
            w[count++] = c.symbol;
            state[i] = c.next + back_bits(&b, c.bits);
            if (b.left < 0) { w[count++] = f->at[state[i ^ 1]].symbol; break; }
        }
    }
    for (usize i = 0; i < count; i++) { if (w[i] > 11) return 0; sum += 1u << w[i] >> 1; }
    if (!sum) return 0;
    const int depth = 32 - __builtin_clz(sum);
    const u32 rest = (1u << depth) - sum;                      // what the last one gets, which has to be a power of two
    if (depth > 11 || rest & (rest - 1)) return 0;
    w[count++] = (u8)(32 - __builtin_clz(rest));
    for (int k = 1; k <= depth; k++) for (usize s = 0; s < count; s++)
        if (w[s] == k) for (u32 i = 0; i < 1u << k >> 1; i++) z->letters[at++] = (cell){(u8)s, (u8)(depth + 1 - k), 0};
    if (at != (usize)1 << depth) return 0;
    z->depth = depth;
    return used;
}
static bool letters_decode(const unzstd *z, u8 *out, usize count, const u8 *p, usize n) {
    backward b;
    if (!back_open(&b, p, n)) return false;
    while (count--) { const cell c = z->letters[back_look(&b, z->depth)]; *out++ = c.symbol; b.left -= c.bits; }
    return b.left == 0;
}

// One packed block. out has `had` bytes from before and room for `cap`. How many there are then, or -1.
static i64 zstd_block(unzstd *z, u8 *out, usize had, usize cap, const u8 *p, usize n) {
    static const u32 LENGTH[36] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 20, 22, 24, 28, 32, 40, 48, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536};
    static const u8 LENGTH_BITS[36] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 3, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    static const u8 MATCH_BITS[53] = {[32] = 1, 1, 1, 1, 2, 2, 3, 3, 4, 4, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}; // each starts where the one before ends, from 3
    static const i16 USUAL_LENGTHS[36] = {4, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 2, 1, 1, 1, 1, 1, -1, -1, -1, -1};
    static const i16 USUAL_OFFSETS[29] = {1, 1, 1, 1, 1, 1, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1};
    static const i16 USUAL_MATCHES[53] = {1, 4, 3, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1, -1, -1};
    const u8 *const end = p + n, *lit = z->literals;
    const usize start = had;
    #define NEED(k) if ((usize)(end - p) < (usize)(k)) return -1
    #define PUT(k) if ((k) > cap - had || (k) > ZSTD_BLOCK - (had - start)) return -1

    // The bytes that are not copies of earlier ones: as they are, one value over and over, or in Huffman codes, whose table can be the one before
    NEED(1);
    const int kind = p[0] & 3, form = p[0] >> 2 & 3;
    usize letters, size;
    if (kind < 2) {
        const usize head = form == 1 ? 2 : form == 3 ? 3 : 1;
        NEED(head);
        letters = head == 1 ? p[0] >> 3 : (usize)(p[0] >> 4 | p[1] << 4 | (head == 3 ? p[2] << 12 : 0));
        p += head; size = kind ? 1 : letters;
        NEED(size);
        if (letters > ZSTD_BLOCK) return -1;
        if (kind) for (usize i = 0; i < letters; i++) z->literals[i] = p[0]; else lit = p;
    } else {
        const usize head = form < 2 ? 3 : (usize)form + 2;
        const int bits = form < 2 ? 10 : form == 2 ? 14 : 18;
        u64 v = 0;
        NEED(head);
        for (usize i = 0; i < head; i++) v |= (u64)p[i] << 8 * i;
        letters = v >> 4 & ((1u << bits) - 1); size = v >> (4 + bits) & ((1u << bits) - 1);
        p += head;
        NEED(size);
        if (letters > ZSTD_BLOCK) return -1;
        const usize table = kind == 2 ? letters_read(z, p, size) : 0;
        if ((kind == 2 && !table) || !z->depth) return -1;
        const u8 *q = p + table;
        usize rest = size - table, part = letters, done = 0;
        if (form) {                                            // in four pieces
            if (rest < 6) return -1;
            part = (letters + 3) / 4; rest -= 6;
            const u8 *sizes = q; q += 6;
            for (int i = 0; i < 3; i++) {
                const usize k = sizes[2 * i] | (usize)sizes[2 * i + 1] << 8;
                if (k > rest || part > letters - done || !letters_decode(z, z->literals + done, part, q, k)) return -1;
                q += k; rest -= k; done += part;
            }
        }
        if (!letters_decode(z, z->literals + done, letters - done, q, rest)) return -1;
    }
    p += size;

    // How to put them together: so many of them, then a copy of what came out so many bytes ago
    NEED(1);
    u32 todo = *p++;
    if (todo == 255) { NEED(2); todo = p[0] + (p[1] << 8) + 0x7f00u; p += 2; }
    else if (todo > 127) { NEED(1); todo = ((todo - 128) << 8) + *p++; }
    if (todo) {
        fse *const table[3] = {&z->lengths, &z->offsets, &z->matches};
        const i16 *const usual[3] = {USUAL_LENGTHS, USUAL_OFFSETS, USUAL_MATCHES};
        static const u8 LOG[3] = {6, 5, 6}, MOST[3] = {9, 8, 9}, SYMBOLS[3] = {36, 29, 53}, LIMIT[3] = {36, 32, 53};
        NEED(1);
        const u8 modes = *p++;
        if (modes & 3) return -1;
        for (int i = 0; i < 3; i++) {
            const int mode = modes >> (6 - 2 * i) & 3;
            if (mode == 0) fse_build(table[i], usual[i], SYMBOLS[i], LOG[i]);
            else if (mode == 1) { NEED(1); if (*p >= LIMIT[i]) return -1; table[i]->log = 0; table[i]->at[0] = (cell){*p++, 0, 0}; }
            else if (mode == 2) { const usize k = fse_read(table[i], p, (usize)(end - p), MOST[i], LIMIT[i]); if (!k) { table[i]->log = -1; return -1; } p += k; }
            else if (table[i]->log < 0) return -1;
        }
        backward b;
        if (!back_open(&b, p, (usize)(end - p))) return -1;
        u32 state[3];
        for (int i = 0; i < 3; i++) state[i] = back_bits(&b, table[i]->log);
        while (todo--) {
            const cell l = z->lengths.at[state[0]], o = z->offsets.at[state[1]], m = z->matches.at[state[2]];
            const u32 named = (1u << o.symbol) + back_bits(&b, o.symbol);
            u32 match = 3, back;
            for (int i = 0; i < m.symbol; i++) match += 1u << MATCH_BITS[i];
            match += back_bits(&b, MATCH_BITS[m.symbol]);
            const u32 length = LENGTH[l.symbol] + back_bits(&b, LENGTH_BITS[l.symbol]);
            u32 *r = z->recent;
            if (named > 3) { back = named - 3; r[2] = r[1]; r[1] = r[0]; r[0] = back; }
            else {
                const u32 which = named - 1 + !length;
                back = which < 3 ? r[which] : r[0] - 1;
                if (which > 1) r[2] = r[1];
                if (which) { r[1] = r[0]; r[0] = back; }
            }
            if (todo) {                                        // in this order
                state[0] = l.next + back_bits(&b, l.bits); state[2] = m.next + back_bits(&b, m.bits); state[1] = o.next + back_bits(&b, o.bits);
            }
            if (b.left < 0 || length > letters) return -1;
            PUT(length); copy(out + had, lit, length); had += length; lit += length; letters -= length;
            PUT(match); if (!back || back > had) return -1;
            for (u32 i = 0; i < match; i++, had++) out[had] = out[had - back]; // they can overlap
        }
        if (b.left) return -1;
    } else if (p != end) return -1;
    PUT(letters); copy(out + had, lit, letters);
    #undef NEED
    #undef PUT
    return (i64)(had + letters);
}
static i64 zstd_read(http_stream *in, u8 *out, usize cap) {    // how many bytes came out, or -1
    static unzstd z;
    usize had = 0;
    #define BYTES(k) ({ u64 v = 0; for (int i = 0; i < (k); i++) { int c = http_next(in); if (c < 0) return -1; v |= (u64)c << 8 * i; } v; })
    if (BYTES(4) != 0xfd2fb528) return -1;
    const u32 about = (u32)BYTES(1), single = about >> 5 & 1;
    if (about & 8) return -1;
    if (!single) BYTES(1);                                     // how much of the output copies can reach back to: at most all of it
    if (BYTES((about & 3) == 3 ? 4 : (int)(about & 3))) return -1; // packed with a dictionary
    BYTES(about >> 6 ? 1 << (about >> 6) : (int)single);       // how much comes out, but the blocks say that too
    z.depth = 0; z.lengths.log = z.offsets.log = z.matches.log = -1;
    z.recent[0] = 1; z.recent[1] = 4; z.recent[2] = 8;
    for (u32 last = 0; !last; ) {
        const u32 head = (u32)BYTES(3), kind = head >> 1 & 3, size = head >> 3;
        last = head & 1;
        if (kind == 3 || size > ZSTD_BLOCK || (kind != 2 && size > cap - had)) return -1;
        if (kind == 1) { const u8 c = (u8)BYTES(1); for (u32 i = 0; i < size; i++) out[had++] = c; }
        else {
            for (u32 i = 0; i < size; i++) z.in[i] = (u8)BYTES(1);
            if (kind == 0) { copy(out + had, z.in, size); had += size; }
            else { const i64 now = zstd_block(&z, out, had, cap, z.in, size); if (now < 0) return -1; had = (usize)now; }
        }
    }
    #undef BYTES
    return (i64)had;
}
