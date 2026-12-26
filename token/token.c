// Sends the token's calls, for testnet.py. src/core.c does the rest.
//
// The instance holds no token state. Each balance and approval has its own persistent entry.
#include "../src/core.c"

typedef struct { u8 code[32]; holder at, addr[3]; const u8 *wasm; usize size; const char *function; bool agree; u32 argc, addresses; writer args; } job;

typedef struct { u8 bytes[8][256]; usize len[8]; bool write[8]; u32 count; } token_keys;
enum { ADMIN_KEY, BALANCE_KEY, END_KEY, AMOUNT_KEY };

static void key_add(token_keys *keys, const job *x, bool write, u32 kind, const holder *a, const holder *b, bool over) {
    if (keys->count == countof(keys->bytes)) die("too many contract keys");
    u8 *buf = keys->bytes[keys->count];
    writer w = {.p = buf, .cap = sizeof keys->bytes[0]};
    w_u32(&w, KEY_CONTRACT_DATA); w_contract(&w, x->at.key);
    if (kind == ADMIN_KEY) { w_u32(&w, SCV_BOOL); w_u32(&w, 0); }
    else if (kind == BALANCE_KEY) w_holder(&w, a);
    else {
        if (kind == AMOUNT_KEY) { w_u32(&w, SCV_MAP); w_u32(&w, 1); w_u32(&w, 1); }
        w_u32(&w, SCV_MAP); w_u32(&w, 1); w_u32(&w, 1);
        w_holder(&w, a); w_holder(&w, b);
        if (kind == AMOUNT_KEY) { w_u32(&w, SCV_BOOL); w_u32(&w, over); }
    }
    w_u32(&w, PERSISTENT);
    if (w.bad) die("contract key is too large");
    for (u32 i = 0; i < keys->count; i++) if (keys->len[i] == w.len && equal(keys->bytes[i], buf, w.len)) {
        keys->write[i] |= write;
        return;
    }
    keys->len[keys->count] = w.len; keys->write[keys->count++] = write;
}
static void key_special(token_keys *keys, const job *x, bool instance, bool write) {
    if (keys->count == countof(keys->bytes)) die("too many contract keys");
    writer w = {.p = keys->bytes[keys->count], .cap = sizeof keys->bytes[0]};
    if (instance) w_instance_key(&w, x->at.key); else w_code_key(&w, x->code);
    keys->len[keys->count] = w.len; keys->write[keys->count++] = write;
}
static int key_compare(const u8 *a, usize an, const u8 *b, usize bn) {
    usize n = an < bn ? an : bn;
    for (usize i = 0; i < n; i++) if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return an == bn ? 0 : an < bn ? -1 : 1;
}
static void key_footprint(footprint *f, token_keys *keys) {
    footprint_begin(f);
    for (int write = 0; write < 2; write++) {
        for (u32 done = 0; done < keys->count; done++) {
            u32 best = keys->count;
            for (u32 i = 0; i < keys->count; i++) if (keys->write[i] == (bool)write && keys->len[i]
                && (best == keys->count || key_compare(keys->bytes[i], keys->len[i], keys->bytes[best], keys->len[best]) < 0)) best = i;
            if (best == keys->count) break;
            w_raw(footprint_add(f, write), keys->bytes[best], keys->len[best]);
            keys->len[best] = 0;
        }
    }
}

static void touch(footprint *f, const job *x) {
    static token_keys keys;
    zero(&keys, sizeof keys);
    if (!x->function) key_add(&keys, x, true, ADMIN_KEY, null, null, false);
    else if (str_eq(x->function, "mint")) {
        key_add(&keys, x, false, ADMIN_KEY, null, null, false);
        key_add(&keys, x, true, BALANCE_KEY, &x->addr[0], null, false);
    } else if (str_eq(x->function, "transfer") || str_eq(x->function, "burn")) {
        key_add(&keys, x, true, BALANCE_KEY, &x->addr[0], null, false);
        if (x->addresses > 1) key_add(&keys, x, true, BALANCE_KEY, &x->addr[1], null, false);
    } else if (str_eq(x->function, "approve") || str_eq(x->function, "transfer_from") || str_eq(x->function, "burn_from")) {
        const bool approve = str_eq(x->function, "approve");
        const holder *from = &x->addr[approve ? 0 : 1], *spender = &x->addr[approve ? 1 : 0];
        key_add(&keys, x, approve, END_KEY, from, spender, false);
        key_add(&keys, x, true, AMOUNT_KEY, from, spender, false);
        key_add(&keys, x, true, AMOUNT_KEY, from, spender, true);
        if (!approve) {
            key_add(&keys, x, true, BALANCE_KEY, from, null, false);
            if (x->addresses > 2) key_add(&keys, x, true, BALANCE_KEY, &x->addr[2], null, false);
        }
    }
    key_special(&keys, x, false, false);
    key_special(&keys, x, true, !x->function);
    key_footprint(f, &keys);
}
static bool tx_code(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    const job *x = what; u8 hash[32];
    return tx_upload(t, network, p, payer, x->wasm, x->size, hash, (tx_resources){.instructions = 3000000, .fee = 20000000});
}
static bool tx_create(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f; const job *x = what;
    touch(&f, x);
    return tx_create_contract(t, network, p, payer, x->code, (const u8[32]){0}, x->argc, &x->args, &f, (tx_resources){.instructions = 1000000, .write_bytes = 1024, .fee = 5000000});
}
static bool tx_call(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f; const job *x = what;
    touch(&f, x);
    return tx_invoke(t, network, p, payer, &(invocation){x->at.key, x->function, x->argc, &x->args, null}, x->agree, &f, (tx_resources){.instructions = 1000000, .write_bytes = 4096, .fee = 60000000});
}

// G..., C..., or either with :NUMBER behind it, for a muxed one.
static void w_address(writer *w, const char *s, holder *out) {
    char a[57] = {0}; u8 key[32]; u64 id = 0;
    const bool contract = s[0] == 'C', mux = str_len(s) > 56 && s[56] == ':';
    if (str_len(s) < 56 || (s[56] && (!mux || !parse_u64(&id, s + 57)))) die("that address is not valid");
    copy(a, s, 56);
    if (!strkey_decode(key, contract ? STRKEY_CONTRACT : STRKEY_ACCOUNT, a)) die("that address is not valid");
    out->is_contract = contract; copy(out->key, key, 32);
    w_u32(w, SCV_ADDRESS); w_u32(w, mux ? (contract ? 5 : 2) : contract);
    if (mux) w_u64(w, id); else if (!contract) w_u32(w, 0);
    w_raw(w, key, 32);
}

ENTRY {
    static const struct { const char *name, *takes; } CALLS[] = { // a: address, n: amount, l: ledger. In capitals: the sender has to agree
        {"mint", "Man"}, {"transfer", "Aan"}, {"approve", "Aanl"}, {"transfer_from", "Aaan"}, {"burn", "An"}, {"burn_from", "Aan"},
    };
    static u8 wasm[65536], b[512]; static job x;
    const char *cmd = argc > 1 ? argv[1] : "", *takes = null;
    u8 net[32]; keypair k; u64 n;
    for (usize i = 0; i < countof(CALLS); i++) if (str_eq(cmd, CALLS[i].name)) takes = CALLS[i].takes;
    if (takes && takes[0] == 'M') takes++;                     // the admin agrees, and is not an argument
    if (!(str_eq(cmd, "keygen") && argc == 3) && !(str_eq(cmd, "create") && argc == 4) && !(takes && (usize)argc == 5 + str_len(takes))) {
        print("token keygen KEYFILE\ntoken create KEYFILE WASM\ntoken FUNCTION KEYFILE CONTRACT WASM ARGUMENT...\nAn address can have :NUMBER behind it. Whoever sends has to be whose agreement the token wants.\n");
        return 2;
    }
    if (str_eq(cmd, "keygen")) { new_key(&k, argv[2], null); print_key(STRKEY_ACCOUNT, k.pub); print("\n"); return 0; }
    load_key(&k, argv[2]); wipe(k.seed, sizeof k.seed); network_id(net, ON->passphrase);
    const i64 size = read_file(argv[takes ? 4 : 3], wasm, sizeof wasm);
    if (size <= 0) die("cannot read the WASM file");
    x.wasm = wasm; x.size = (usize)size; sha256(x.code, wasm, x.size);
    x.args = (writer){.p = b, .cap = sizeof b};
    const holder me = account_of(k.pub);
    if (!takes) {
        x.at.is_contract = true; contract_id(x.at.key, net, &me, (const u8[32]){0});
        x.argc = 1; w_holder(&x.args, &me);
        deliver("the code", argv[2], null, tx_code, &x); deliver("the token", argv[2], null, tx_create, &x);
        print("token "); print_key(STRKEY_CONTRACT, x.at.key); print("\n");
        return unproven ? UNSURE : 0;
    }
    if (!strkey_decode(x.at.key, STRKEY_CONTRACT, argv[3])) die("CONTRACT is not valid");
    x.function = cmd; x.agree = true; x.argc = (u32)str_len(takes);
    for (u32 i = 0; i < x.argc; i++) {
        const char *s = argv[5 + i];
        if (takes[i] == 'A' || takes[i] == 'a') { w_address(&x.args, s, &x.addr[x.addresses++]); continue; }
        if (!parse_u64(&n, s)) die("expected a number");
        if (takes[i] == 'n') { w_u32(&x.args, SCV_I128); w_u64(&x.args, 0); w_u64(&x.args, n); }
        else { if (n >> 32) die("that is no ledger"); w_u32(&x.args, SCV_U32); w_u32(&x.args, (u32)n); }
    }
    const bool sent = deliver(null, argv[2], null, tx_call, &x);
    return unproven ? UNSURE : !sent;
}
