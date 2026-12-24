// Strkey: how people write keys (G..., S..., C...). The protocol never sees this text; it is for reading and typing only.
// base32(version byte, 32 bytes, CRC-16/XMODEM little-endian)

enum { STRKEY_ACCOUNT = 6 << 3, STRKEY_SEED = 18 << 3, STRKEY_CONTRACT = 2 << 3 }; // 'G', 'S', 'C'
static const char B32[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

static u16 crc16(const u8 *p, usize n) {
    u32 c = 0;
    while (n--) {
        c ^= (u32)*p++ << 8;
        for (int i = 0; i < 8; i++) c = c & 0x8000 ? c << 1 ^ 0x1021 : c << 1;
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
        for (bits += 8; bits >= 5; bits -= 5) out[n++] = B32[acc >> (bits - 5) & 31];
    }
    out[n] = 0;
    wipe(b, sizeof b);
}
static bool strkey_decode(u8 key[32], u8 version, const char *s) {
    u8 b[35];
    u32 acc = 0;
    int bits = 0, n = 0;
    if (str_len(s) != 56) return false;
    for (; *s; s++) {
        int v = *s >= 'A' && *s <= 'Z' ? *s - 'A' : *s >= '2' && *s <= '7' ? *s - '2' + 26 : -1;
        if (v < 0) return false;
        acc = acc << 5 | (u32)v;
        bits += 5;
        if (bits >= 8) { bits -= 8; b[n++] = (u8)(acc >> bits); }
    }
    u16 c = crc16(b, 33);
    bool ok = b[0] == version && b[33] == (u8)c && b[34] == (u8)(c >> 8);
    if (ok) copy(key, b + 1, 32);
    wipe(b, sizeof b);
    return ok;
}
static void print_key(u8 version, const u8 key[32]) { char s[57]; strkey_encode(s, version, key); print(s); }
