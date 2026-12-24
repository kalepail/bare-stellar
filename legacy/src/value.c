// Contract values and ledger entries, written on the command line. For calling anything, whatever it was written in.
//
//   7   i128:7   true   false   void   sym:name   hex:00ff   file:PATH (its bytes)   G...   C...   me (the sender)   xlm (XLM's contract)   [a,b,c]

static bool parse_address(holder *h, const char *s, const u8 me[32], const u8 xlm[32]) {
    if (str_eq(s, "me")) { h->is_contract = false; copy(h->key, me, 32); return true; }
    if (str_eq(s, "xlm")) { h->is_contract = true; copy(h->key, xlm, 32); return true; }
    return parse_holder(h, s);
}
static bool w_value(writer *w, const char **at, const u8 me[32], const u8 xlm[32], int depth) { // stops after the value
    static u8 bytes[65536];
    char s[512];
    usize n = 0;
    u64 v;
    holder h;
    if (**at == '[') {
        if (depth == 8) return false;
        w_u32(w, SCV_VEC); w_u32(w, 1);
        usize count = w->len;
        u32 items = 0;
        w_u32(w, 0);
        for (++*at; **at != ']'; items++) {
            if (items && *(*at)++ != ',') return false;
            if (!w_value(w, at, me, xlm, depth + 1)) return false;
        }
        ++*at;
        if (!w->bad) store32be(w->p + count, items);
        return !w->bad;
    }
    for (; **at && (!depth || (**at != ',' && **at != ']')); s[n++] = *(*at)++) if (n == sizeof s - 1) return false;
    s[n] = 0;
    if (str_eq(s, "void")) w_u32(w, SCV_VOID);
    else if (str_eq(s, "true") || str_eq(s, "false")) { w_u32(w, SCV_BOOL); w_u32(w, *s == 't'); }
    else if (str_starts(s, "i128:")) { if (!parse_u64(&v, s + 5) || v >> 63) return false; w_u32(w, SCV_I128); w_u64(w, 0); w_u64(w, v); }
    else if (str_starts(s, "sym:")) { if (n - 4 > 32) return false; w_u32(w, SCV_SYMBOL); w_var(w, s + 4, n - 4); }
    else if (str_starts(s, "hex:")) { i64 size = parse_hex(bytes, sizeof bytes, s + 4); if (size < 0) return false; w_u32(w, SCV_BYTES); w_var(w, bytes, (usize)size); }
    else if (str_starts(s, "file:")) { i64 size = read_file(s + 5, bytes, sizeof bytes); if (size < 0) return false; w_u32(w, SCV_BYTES); w_var(w, bytes, (usize)size); }
    else if (parse_address(&h, s, me, xlm)) w_holder(w, &h);
    else { if (!parse_u64(&v, s) || v >> 32) return false; w_u32(w, SCV_U32); w_u32(w, (u32)v); }
    return !w->bad;
}
static bool w_one_value(writer *w, const char *s, const u8 me[32], const u8 xlm[32]) { return w_value(w, &s, me, xlm, 0) && !*s; }

// What a raw call touches besides the contract itself, who agrees to it, and its values:
//   write   the contract's instance is written          sign         the sender agrees to this call
//   +xlm    XLM's contract is used                      sign:WALLET  the wallet does
//   +balance:ADDRESS   +allowance:OWNER:SPENDER         entries of XLM's contract, written
//   +data:VALUE        the contract's own persistent entry under that key, written
//   +contract:C-ADDRESS:WASM-HASH   another contract is used, and each +data after it is one of its entries
//   +code:WASM-HASH                 another contract's code is used, for creating it or for turning into it
//   work=N             allow N million instructions
//   -- C-ADDRESS|xlm FUNCTION VALUES...   whoever agrees also agrees to this call, which the first one makes. As often as needed
enum { CALLS = 4 };
typedef struct { footprint f; tx_resources r; invocation call[CALLS]; writer args[CALLS]; u32 calls; u8 at[CALLS][32]; bool sign; const char *from; u8 encoded[65536]; } raw_call;
static const char *parse_raw(raw_call *c, const u8 id[32], const u8 *code, bool creates, int argc, char **argv, const u8 me[32], const u8 xlm[32]) {
    bool write = creates;
    u8 other[32];                 // the contract that +data: means
    copy(other, id, 32);
    c->args[0] = (writer){.p = c->encoded, .cap = sizeof c->encoded};
    c->call[0] = (invocation){.contract = id, .args = c->args};
    c->r = (tx_resources){.instructions = 3000000, .write_bytes = 1024, .fee = 5000000};
    c->calls = 1; c->sign = false; c->from = null;
    footprint_begin(&c->f);
    for (int i = 0; i < argc; i++) {
        const char *s = argv[i];
        holder h, spender;
        u64 v;
        writer *args = &c->args[c->calls - 1];
        if (str_eq(s, "--")) {
            if (c->calls == CALLS) return "too many calls after --";
            if (i + 2 >= argc || !parse_address(&h, argv[i + 1], me, xlm) || !h.is_contract) return "-- takes a contract, a function and values";
            copy(c->at[c->calls], h.key, 32);
            c->args[c->calls] = (writer){.p = args->p + args->len, .cap = args->cap - args->len};
            c->call[c->calls] = (invocation){.contract = c->at[c->calls], .function = argv[i + 2], .args = &c->args[c->calls]};
            c->calls++; i += 2;
            continue;
        }
        if (str_eq(s, "write")) write = true;
        else if (str_eq(s, "sign")) c->sign = true;
        else if (str_starts(s, "sign:")) c->from = s + 5;
        else if (str_eq(s, "+xlm")) w_instance_key(footprint_add(&c->f, false), xlm);
        else if (str_starts(s, "work=")) { if (!parse_u64(&v, s + 5) || v > 400) return "work=N takes a number of millions, up to 400"; c->r.instructions = (u32)v * 1000000; }
        else if (str_starts(s, "+balance:")) { if (!parse_address(&h, s + 9, me, xlm)) return "+balance: takes an address"; touch_balance(&c->f, &c->r, xlm, &h); }
        else if (str_starts(s, "+allowance:")) {
            char owner[57];
            usize n = 0;
            for (s += 11; *s && *s != ':' && n < 56; ) owner[n++] = *s++;
            owner[n] = 0;
            if (*s != ':' || !parse_address(&h, owner, me, xlm) || !parse_address(&spender, s + 1, me, xlm)) return "+allowance: takes two addresses";
            writer *w = footprint_add(&c->f, true);
            w_u32(w, KEY_CONTRACT_DATA); w_contract(w, xlm);
            w_u32(w, SCV_VEC); w_u32(w, 1); w_u32(w, 2); w_u32(w, SCV_SYMBOL); w_var(w, "Allowance", 9); w_u32(w, SCV_MAP); w_u32(w, 1); w_u32(w, 2);
            w_u32(w, SCV_SYMBOL); w_var(w, "from", 4); w_holder(w, &h);
            w_u32(w, SCV_SYMBOL); w_var(w, "spender", 7); w_holder(w, &spender);
            w_u32(w, TEMPORARY);
        } else if (str_starts(s, "+contract:")) {
            char text[57] = {0};
            usize n = 0;
            u8 hash[32];
            for (s += 10; *s && *s != ':' && n < 56; ) text[n++] = *s++;
            if (*s != ':' || !strkey_decode(other, STRKEY_CONTRACT, text) || parse_hex(hash, 32, s + 1) != 32) return "+contract: takes a contract's address and its code's hash";
            w_instance_key(footprint_add(&c->f, false), other);
            w_code_key(footprint_add(&c->f, false), hash);
        } else if (str_starts(s, "+code:")) {
            u8 hash[32];
            if (parse_hex(hash, 32, s + 6) != 32) return "+code: takes a hash";
            w_code_key(footprint_add(&c->f, false), hash);
        } else if (str_starts(s, "+data:")) {
            writer *w = footprint_add(&c->f, true);
            w_u32(w, KEY_CONTRACT_DATA); w_contract(w, other);
            if (!w_one_value(w, s + 6, me, xlm)) return "+data: takes a value";
            w_u32(w, PERSISTENT);
        } else if (!w_one_value(args, s, me, xlm)) return "that is not a value: use 7, i128:7, true, false, void, sym:name, hex:00ff, file:PATH, an address, me, xlm or [a,b]";
        else c->call[c->calls - 1].argc++;
    }
    if (code) w_code_key(footprint_add(&c->f, false), code);
    w_instance_key(footprint_add(&c->f, write), id);
    return null;
}
