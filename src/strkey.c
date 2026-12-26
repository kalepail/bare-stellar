// Strkey: how people write keys (G..., S..., C...). The protocol never sees this text; it is for reading and typing only.
// base32(version byte, 32 bytes, CRC-16/XMODEM little-endian). M... and W... are G... and C... with 8 bytes more, a number
// S... is a secret, so nothing here branches on what a text says or uses it as an index. That it is not a key at all may show.

enum { STRKEY_ACCOUNT = 6 << 3, STRKEY_SEED = 18 << 3, STRKEY_CONTRACT = 2 << 3, STRKEY_HASH = 23 << 3, STRKEY_MUXED_ACCOUNT = 12 << 3, STRKEY_MUXED_CONTRACT = 22 << 3 }; // 'G', 'S', 'C', 'X', 'M', 'W'

static u16 crc16(const u8 *p, usize n) {
    u32 c = 0;
    while (n--) {
        c ^= (u32)*p++ << 8;
        for (int i = 0; i < 8; i++) c = c << 1 ^ (0x1021 & -(c >> 15 & 1));
    }
    return (u16)c;
}
static void strkey_encode(char out[57], u8 version, const u8 key[32]) {
    u8 b[35];
    b[0] = version;
    copy(b + 1, key, 32);
    u16 c = crc16(b, 33);
    b[33] = (u8)c;
    b[34] = (u8)(c >> 8);
    u32 acc = 0;
    int bits = 0, n = 0;
    for (int i = 0; i < 35; i++) {
        acc = acc << 8 | b[i];
        for (bits += 8; bits >= 5; bits -= 5) {
            i32 v = acc >> (bits - 5) & 31;
            out[n++] = (char)('A' + v - ((25 - v) >> 31 & 41));  // A to Z, and then 2 to 7, which come 41 earlier
        }
    }
    out[n] = 0;
    wipe(b, sizeof b);
}
static bool strkey_read(u8 *out, usize size, u8 version, const char *s) { // size: 32, or 40 with a number
    u8 b[43];
    u32 acc = 0, bad = 0;
    int bits = 0, n = 0;
    const usize letters = size == 32 ? 56 : 69;
    if (str_len(s) != letters) return false;
    for (usize i = 0; i < letters; i++) {
        i32 up = (u8)s[i] - 'A', low = (u8)s[i] - '2';
        i32 is_up = (~up & (up - 26)) >> 31, is_low = (~low & (low - 6)) >> 31;  // all ones for A to Z, and for 2 to 7
        bad |= (u32)~(is_up | is_low);
        acc = acc << 5 | (u32)((up & is_up) | ((low + 26) & is_low));
        bits += 5;
        if (bits >= 8) { bits -= 8; b[n++] = (u8)(acc >> bits); }
    }
    u16 c = crc16(b, size + 1);
    bad |= (u32)(b[0] ^ version) | (u32)(b[size + 1] ^ (u8)c) | (u32)(b[size + 2] ^ c >> 8) | (acc & ((1u << bits) - 1)); // 69 letters have a bit to spare, which is 0
    bool ok = !bad;
    if (ok) copy(out, b + 1, size);
    wipe(b, sizeof b);
    return ok;
}
static bool strkey_decode(u8 key[32], u8 version, const char *s) { return strkey_read(key, 32, version, s); }
static void print_key(u8 version, const u8 key[32]) { char s[57]; strkey_encode(s, version, key); print(s); }
