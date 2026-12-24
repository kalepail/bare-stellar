// Sends the token's calls, for testnet.py. src/core.c does the rest.
//
// All that the token stores is in one entry, with its instance. So every call touches the same two entries, whatever it does.
#include "../src/core.c"

typedef struct { u8 code[32]; holder at; const u8 *wasm; usize size; const char *function; bool agree; u32 argc, days; writer args; } job;

static void touch(footprint *f, const job *x) {
    footprint_begin(f);
    w_code_key(footprint_add(f, false), x->code); w_instance_key(footprint_add(f, true), x->at.key);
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
    return tx_invoke(t, network, p, payer, &(invocation){x->at.key, x->function, x->argc, &x->args}, x->agree, &f, (tx_resources){.instructions = 1000000, .write_bytes = 4096, .fee = 60000000});
}

// G..., C..., or either with :NUMBER behind it, for a muxed one.
static void w_address(writer *w, const char *s) {
    char a[57] = {0}; u8 key[32]; u64 id = 0;
    const bool contract = s[0] == 'C', mux = str_len(s) > 56 && s[56] == ':';
    if (str_len(s) < 56 || (s[56] && (!mux || !parse_u64(&id, s + 57)))) die("that address is not valid");
    copy(a, s, 56);
    if (!strkey_decode(key, contract ? STRKEY_CONTRACT : STRKEY_ACCOUNT, a)) die("that address is not valid");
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
    load_key(&k, argv[2]); network_id(net, ON->passphrase);
    const i64 size = read_file(argv[takes ? 4 : 3], wasm, sizeof wasm);
    if (size <= 0) die("cannot read the WASM file");
    x.wasm = wasm; x.size = (usize)size; sha256(x.code, wasm, x.size);
    x.args = (writer){.p = b, .cap = sizeof b};
    const holder me = account_of(k.pub);
    if (!takes) {
        x.at.is_contract = true; contract_id(x.at.key, net, &me, (const u8[32]){0});
        x.argc = 1; w_holder(&x.args, &me);
        deliver("the code", &k, null, tx_code, &x); deliver("the token", &k, null, tx_create, &x);
        print("token "); print_key(STRKEY_CONTRACT, x.at.key); print("\n");
        return unproven ? UNSURE : 0;
    }
    if (!strkey_decode(x.at.key, STRKEY_CONTRACT, argv[3])) die("CONTRACT is not valid");
    x.function = cmd; x.agree = true; x.argc = (u32)str_len(takes);
    for (u32 i = 0; i < x.argc; i++) {
        const char *s = argv[5 + i];
        if (takes[i] == 'A' || takes[i] == 'a') { w_address(&x.args, s); continue; }
        if (!parse_u64(&n, s)) die("expected a number");
        if (takes[i] == 'n') { w_u32(&x.args, SCV_I128); w_u64(&x.args, 0); w_u64(&x.args, n); }
        else { if (n >> 32) die("that is no ledger"); w_u32(&x.args, SCV_U32); w_u32(&x.args, (u32)n); }
    }
    const bool sent = deliver(null, &k, null, tx_call, &x);
    return unproven ? UNSURE : !sent;
}
