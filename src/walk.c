// Finding something inside XDR that other people wrote. Searching for its bytes is not enough: a transaction can carry
// any bytes as an argument, and an account can be created with any 32 bytes as its address, so a copy of our
// transaction or its hash can sit where it means something else. This walks the structure, so a match counts only in
// the right place. Anything it does not know makes the whole thing unreadable, never "not found".

// A shape is a string: i = 4 bytes, l = 8, h = 32, s = counted bytes, ?x = optional x, *x = counted list of x, and any
// other letter is a name from the table. A name with one STRUCT row is just that shape. A name with several rows starts
// with a 4-byte tag that picks the row. OTHER covers every tag not listed: error codes, which carry nothing.
enum { STRUCT = -0x7fff, OTHER = -0x7ffe };                    // no tag is so low
static const struct { char name; i16 tag; const char *shape; } SHAPES[] = {
    // Transaction sets and envelopes
    {'W', 1, "h*H"}, {'H', 0, "*J"}, {'H', 1, "?l*S"}, {'J', 0, "?l*T"}, {'S', STRUCT, "*e"}, {'e', STRUCT, "*T"},
    {'T', 0, "hil?wN*qz*D"}, {'T', 2, "MilUN*qX*D"}, {'T', 5, "MlTz*D"}, {'D', STRUCT, "is"}, {'z', 0, ""}, {'w', STRUCT, "ll"},
    {'U', 0, ""}, {'U', 1, "w"}, {'U', 2, "?w?l?lli*G"}, {'N', 0, ""}, {'N', 1, "s"}, {'N', 2, "l"}, {'N', 3, "h"}, {'N', 4, "h"},
    {'X', 0, ""}, {'X', 1, "r*L*Liiil"}, {'r', 0, ""}, {'r', 1, "*i"}, {'q', STRUCT, "?MO"},
    // Operations, in order
    {'O', 0, "Kl"}, {'O', 1, "Mal"}, {'O', 2, "alMal*a"}, {'O', 3, "aalll"}, {'O', 4, "aall"}, {'O', 5, "?K?i?i?i?i?i?i?s?b"}, {'O', 6, "tl"},
    {'O', 7, "Koi"}, {'O', 8, "M"}, {'O', 9, ""}, {'O', 10, "s?s"}, {'O', 11, "l"}, {'O', 12, "aalll"}, {'O', 13, "alMal*a"}, {'O', 14, "al*c"},
    {'O', 15, "B"}, {'O', 16, "K"}, {'O', 17, ""}, {'O', 18, "R"}, {'O', 19, "aMl"}, {'O', 20, "B"}, {'O', 21, "Kaii"}, {'O', 22, "hllll"},
    {'O', 23, "hlll"}, {'O', 24, "F*E"}, {'O', 25, "zi"}, {'O', 26, "z"},
    // Accounts, assets, signers, claims, ledger keys
    {'K', 0, "h"}, {'M', 0, "h"}, {'M', 0x100, "lh"}, {'a', 0, ""}, {'a', 1, "iK"}, {'a', 2, "iiiK"}, {'o', 1, "i"}, {'o', 2, "iii"},
    {'t', 0, ""}, {'t', 1, "iK"}, {'t', 2, "iiiK"}, {'t', 3, "p"}, {'p', 0, "aai"}, {'y', 0, ""}, {'y', 1, "iK"}, {'y', 2, "iiiK"}, {'y', 3, "h"},
    {'G', 0, "h"}, {'G', 1, "h"}, {'G', 2, "h"}, {'G', 3, "hs"}, {'b', STRUCT, "Gi"}, {'B', 0, "h"}, {'c', 0, "KP"}, {'P', 0, ""}, {'P', 1, "*P"},
    {'P', 2, "*P"}, {'P', 3, "?P"}, {'P', 4, "l"}, {'P', 5, "l"}, {'R', 0, "L"}, {'R', 1, "KG"}, {'L', 0, "K"}, {'L', 1, "Ky"}, {'L', 2, "Kl"},
    {'L', 3, "Ks"}, {'L', 4, "B"}, {'L', 5, "h"}, {'L', 6, "dVi"}, {'L', 7, "h"}, {'L', 8, "i"}, {'L', 9, "h"},
    // Contract calls: values by type number, addresses, functions, authorizations
    {'V', 0, "i"}, {'V', 1, ""}, {'V', 2, "ii"}, {'V', 3, "i"}, {'V', 4, "i"}, {'V', 5, "l"}, {'V', 6, "l"}, {'V', 7, "l"}, {'V', 8, "l"},
    {'V', 9, "ll"}, {'V', 10, "ll"}, {'V', 11, "h"}, {'V', 12, "h"}, {'V', 13, "s"}, {'V', 14, "s"}, {'V', 15, "s"}, {'V', 16, "?*V"},
    {'V', 17, "?*m"}, {'V', 18, "d"}, {'V', 19, "x?*m"}, {'V', 20, ""}, {'V', 21, "l"}, {'V', 22, "s"}, {'m', STRUCT, "VV"},
    {'d', 0, "K"}, {'d', 1, "h"}, {'d', 2, "lh"}, {'d', 3, "B"}, {'d', 4, "h"}, {'d', 5, "lh"}, {'x', 0, "h"}, {'x', 1, ""}, {'x', 2, "ds"},
    {'I', 0, "dh"}, {'I', 1, "a"}, {'F', 0, "ds*V"}, {'F', 1, "Ix"}, {'F', 2, "s"}, {'F', 3, "Ix*V"}, {'f', 0, "ds*V"}, {'f', 1, "Ix"},
    {'f', 2, "Ix*V"}, {'n', STRUCT, "f*n"}, {'E', STRUCT, "Cn"}, {'C', 0, ""}, {'C', 1, "dliV"}, {'C', 2, "dliV"}, {'C', 3, "dliV*g"}, {'g', STRUCT, "dV*g"},
    // Results: Q is a transaction's hash, fee and outcome; a fee bump holds a second Q for the transaction inside it
    {'Q', STRUCT, "hlZz"}, {'Z', 0, "*u"}, {'Z', -1, "*u"}, {'Z', 1, "Q"}, {'Z', -13, "Q"}, {'Z', OTHER, ""}, {'u', 0, "v"}, {'u', OTHER, ""},
    {'v', 0, "i"}, {'v', 1, "i"}, {'v', 2, "1"}, {'v', 3, "2"}, {'v', 4, "2"}, {'v', 5, "i"}, {'v', 6, "i"}, {'v', 7, "i"}, {'v', 8, "4"},
    {'v', 9, "5"}, {'v', 10, "i"}, {'v', 11, "i"}, {'v', 12, "2"}, {'v', 13, "1"}, {'v', 14, "7"}, {'v', 15, "i"}, {'v', 16, "i"}, {'v', 17, "i"},
    {'v', 18, "i"}, {'v', 19, "i"}, {'v', 20, "i"}, {'v', 21, "i"}, {'v', 22, "i"}, {'v', 23, "i"}, {'v', 24, "8"}, {'v', 25, "i"}, {'v', 26, "i"},
    {'1', 0, "*AKal"}, {'1', -9, "a"}, {'1', OTHER, ""}, {'2', 0, "*A3"}, {'2', OTHER, ""}, {'3', 0, "j"}, {'3', 1, "j"}, {'3', 2, ""},
    {'j', STRUCT, "Klaalliz"}, {'4', 0, "l"}, {'4', OTHER, ""}, {'5', 0, "*6"}, {'5', OTHER, ""}, {'6', STRUCT, "Kl"}, {'7', 0, "B"}, {'7', OTHER, ""},
    {'8', 0, "h"}, {'8', OTHER, ""}, {'A', 0, "hlalal"}, {'A', 1, "Klalal"}, {'A', 2, "halal"},
    // What a ledger did, as the store of single ledgers has it. The letters have run out. '{' is a transaction: its result, and what it changed
    {'{', STRUCT, "zQ*;>*;"}, {'>', 4, "z*;*@*;?[*]*]"}, {'@', STRUCT, "z*;*<"}, {'[', STRUCT, "_?V"}, {'_', 0, ""}, {'_', 1, "zlll"}, {']', STRUCT, "i<"},
    {'<', STRUCT, "z?hi="}, {'=', 0, "*VV"}, {'!', 0, ""}, {'!', 1, "zl"}, {'|', 0, ""}, {'|', 1, "iz"}, {';', 0, "$"}, {';', 1, "$"}, {';', 2, "L"}, {';', 3, "$"}, {';', 4, "$"},
    // The entries of the ledger, by kind
    {'$', STRUCT, "i%&"}, {'&', 0, ""}, {'&', 1, "?Kz"}, {'%', 0, "Klli?Kisi*b("}, {'%', 1, "Kylli,"}, {'%', 2, "j"}, {'%', 3, "Kssz"}, {'%', 4, "B*cal."},
    {'%', 5, "h/"}, {'%', 6, "zdViV"}, {'%', 7, ":hs"}, {'%', 9, "hi"}, {'(', 0, ""}, {'(', 1, "w)"}, {')', 0, ""}, {')', 2, "ii*?K+"}, {'+', 0, ""}, {'+', 3, "zil"},
    {',', 0, ""}, {',', 1, "w-"}, {'-', 0, ""}, {'-', 2, "iz"}, {'.', 0, ""}, {'.', 1, "zi"}, {'/', 0, "aaillll"}, {':', 0, ""}, {':', 1, "zzlllll"},
};
typedef struct { char in; const void *start; usize size; reader found; u32 count; } search; // the first `in` that begins with these bytes, and how many do

static const char *walk_item(reader *r, const char *p, search *s, int depth, bool absent) { // returns what follows the item in the shape
    static u8 first[128];                                      // row number + 1 where each name starts, filled in once
    char c = *p++;
    if (c == '?') {
        u32 has = absent ? 0 : r_u32(r);
        if (has > 1) r->bad = true;
        return walk_item(r, p, s, depth, absent || !has);
    }
    if (c == '*') {
        u32 n = absent ? 0 : r_count(r, 4);
        const char *next = walk_item(r, p, s, depth, true);
        while (n-- && !r->bad) walk_item(r, p, s, depth, false);
        return next;
    }
    if (absent || r->bad) return p;
    u32 len;
    if (c == 'i') { r_raw(r, 4); return p; }
    if (c == 'l') { r_raw(r, 8); return p; }
    if (c == 'h') { r_raw(r, 32); return p; }
    if (c == 's') { r_var(r, &len, 0xffffffff); return p; }

    _Static_assert(countof(SHAPES) < 255, "row numbers fit in a byte");
    if (!first['W']) for (usize i = countof(SHAPES); i--; ) first[(u8)SHAPES[i].name] = (u8)(i + 1);
    const u8 *start = r->p;
    usize i = first[(u8)c] - 1u;
    if (SHAPES[i].tag != STRUCT) {
        i32 tag = (i32)r_u32(r);
        while (i < countof(SHAPES) && SHAPES[i].name == c && SHAPES[i].tag != tag && SHAPES[i].tag != OTHER) i++;
        if (i == countof(SHAPES) || SHAPES[i].name != c) r->bad = true;
    }
    if (depth == 0) r->bad = true;                             // nested deeper than anything real
    if (r->bad) return p;
    for (const char *q = SHAPES[i].shape; *q && !r->bad; ) q = walk_item(r, q, s, depth - 1, false);
    if (c == s->in && !r->bad && s->size <= (usize)(r->p - start) && equal(start, s->start, s->size) && !s->count++) s->found = (reader){start, r->p, false};
    return p;
}

static void walk(reader *r, const char *shape) { search nothing = {0}; while (*shape && !r->bad) shape = walk_item(r, shape, &nothing, 2000, false); }

typedef enum { ABSENT, PRESENT, UNREADABLE } presence;
static presence find(reader whole, const char *shape, char in, const void *start, usize size, reader *at) { // at: all of the item found
    search s = {in, start, size, {null, null, false}, 0};
    while (*shape && !whole.bad) shape = walk_item(&whole, shape, &s, 2000, false);
    if (whole.bad || r_left(&whole)) return UNREADABLE;
    if (at) *at = s.found;
    return s.found.p ? PRESENT : ABSENT;
}
static u32 count(reader whole, const char *shape, char in, const void *start, usize size) {
    search s = {in, start, size, {null, null, false}, 0};
    while (*shape && !whole.bad) shape = walk_item(&whole, shape, &s, 2000, false);
    return s.count;
}
