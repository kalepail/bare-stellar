// gzip (RFC 1952) and DEFLATE (RFC 1951), streaming: input comes from an HTTP stream, output is pulled
// a piece at a time, and the caller may stop whenever it has what it needs. Memory use is fixed.

typedef struct { u16 count[16], symbol[288]; } huffman;
typedef struct {
    http_stream *in;
    u32 bits; int nbits;
    int state;                 // 0 needs a block header, 1 stored, 2 compressed, 3 finished, -1 broken
    bool last;
    u32 stored, copy_len, copy_dist;
    huffman lit, dist;
    u64 out;                   // bytes produced so far
    u8 window[32768];
} inflater;

static u32 inf_bits(inflater *z, int n) {
    while (z->nbits < n) {
        int c = http_next(z->in);
        if (c < 0) { z->state = -1; return 0; }
        z->bits |= (u32)c << z->nbits;
        z->nbits += 8;
    }
    u32 v = z->bits & ((1u << n) - 1);
    z->bits >>= n;
    z->nbits -= n;
    return v;
}
static bool huffman_build(huffman *h, const u8 *lengths, int n) {
    u16 offset[16];
    int left = 1;
    zero(h->count, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[lengths[i]]++;
    h->count[0] = 0;
    for (int i = 1; i < 16; i++) { left = 2 * left - h->count[i]; if (left < 0) return false; } // more codes than fit
    offset[1] = 0;
    for (int i = 1; i < 15; i++) offset[i + 1] = offset[i] + h->count[i];
    for (int i = 0; i < n; i++) if (lengths[i]) h->symbol[offset[lengths[i]]++] = (u16)i;
    return true;
}
static int huffman_next(inflater *z, const huffman *h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= (int)inf_bits(z, 1);
        int count = h->count[len];
        if (code - first < count) return h->symbol[index + code - first];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    z->state = -1;
    return -1;
}
static void inf_block(inflater *z) {
    u8 len[320];
    z->last = inf_bits(z, 1);
    u32 type = inf_bits(z, 2);
    if (z->state < 0) return;
    if (type == 0) {
        z->bits = 0; z->nbits = 0;
        u32 n = inf_bits(z, 16), inverse = inf_bits(z, 16);
        if ((n ^ 0xffff) != inverse) { z->state = -1; return; }
        z->stored = n;
        z->state = 1;
    } else if (type == 1) {
        for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        huffman_build(&z->lit, len, 288);
        for (int i = 0; i < 30; i++) len[i] = 5;
        huffman_build(&z->dist, len, 30);
        z->state = 2;
    } else if (type == 2) {
        static const u8 order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        int nlit = (int)inf_bits(z, 5) + 257, ndist = (int)inf_bits(z, 5) + 1, ncode = (int)inf_bits(z, 4) + 4, i = 0;
        zero(len, 19);
        for (int j = 0; j < ncode; j++) len[order[j]] = (u8)inf_bits(z, 3);
        if (nlit > 286 || ndist > 30 || !huffman_build(&z->lit, len, 19)) { z->state = -1; return; }
        while (i < nlit + ndist) {
            int s = huffman_next(z, &z->lit), repeat = 1;
            u8 value = (u8)s;
            if (s < 0) return;
            if (s == 16) { if (!i) { z->state = -1; return; } value = len[i - 1]; repeat = 3 + (int)inf_bits(z, 2); }
            else if (s == 17) { value = 0; repeat = 3 + (int)inf_bits(z, 3); }
            else if (s == 18) { value = 0; repeat = 11 + (int)inf_bits(z, 7); }
            if (i + repeat > nlit + ndist) { z->state = -1; return; }
            while (repeat--) len[i++] = value;
        }
        if (!huffman_build(&z->lit, len, nlit) || !huffman_build(&z->dist, len + nlit, ndist)) { z->state = -1; return; }
        z->state = 2;
    } else z->state = -1;
}
static bool inflate_start(inflater *z, http_stream *in) {
    zero(z, sizeof *z);
    z->in = in;
    u8 h[10];
    for (int i = 0; i < 10; i++) { int c = http_next(in); if (c < 0) return false; h[i] = (u8)c; }
    if (h[0] != 0x1f || h[1] != 0x8b || h[2] != 8) return false;
    if (h[3] & 4) { int a = http_next(in), b = http_next(in); for (int n = a | b << 8; n > 0; n--) http_next(in); }
    if (h[3] & 8) while (http_next(in) > 0) {}
    if (h[3] & 16) while (http_next(in) > 0) {}
    if (h[3] & 2) { http_next(in); http_next(in); }
    return true;
}
// Fills p with exactly n bytes. False at the end of the data or if it is damaged; z->state says which.
static bool inflate_read(inflater *z, u8 *p, usize n) {
    static const u16 lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const u8 lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const u16 dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const u8 dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    while (n) {
        u8 b;
        if (z->copy_len) { b = z->window[(z->out - z->copy_dist) & 32767]; z->copy_len--; }
        else if (z->state == 0) { if (z->last) z->state = 3; else inf_block(z); continue; }
        else if (z->state == 1) { if (!z->stored) { z->state = 0; continue; } b = (u8)inf_bits(z, 8); z->stored--; }
        else if (z->state == 2) {
            int s = huffman_next(z, &z->lit);
            if (s < 0) return false;
            if (s == 256) { z->state = 0; continue; }
            if (s > 256) {
                if (s > 285) { z->state = -1; return false; }
                z->copy_len = lbase[s - 257] + inf_bits(z, lext[s - 257]);
                int d = huffman_next(z, &z->dist);
                if (d < 0 || d > 29) { z->state = -1; return false; }
                z->copy_dist = dbase[d] + inf_bits(z, dext[d]);
                if (z->copy_dist > z->out) { z->state = -1; return false; }
                continue;
            }
            b = (u8)s;
        } else return false;
        if (z->state < 0) return false;
        z->window[z->out++ & 32767] = b;
        *p++ = b;
        n--;
    }
    return true;
}
