// Transactions, written straight to wire bytes. See spec/03-transaction-bytes.md.
//
// What gets signed is SHA-256(network id || envelope up to the signatures), so the network id sits directly in
// front of the envelope in one buffer. The transaction is written once, hashed in place, and sent from here.

enum { TX_CAP = 132096 }; // the network's own limit on a transaction
typedef struct {
    u8 buf[32 + TX_CAP];
    writer w;
    u8 hash[32];  // the transaction's identity on the network, set by tx_sign
} transaction;

// A sequence number can be used once per account, so two transactions with the same one can never both be applied.
// Normally it has to be exactly the account's current number plus one, which means knowing account state. With
// max_ledger set it only has to be higher, and the transaction is valid only in ledgers before that one. prepare() in
// client.c picks both. max_ledger 0: exactly the next number, and valid forever.
//
// by: the permission in it that does not depend on who sends it, if there is one. See permission_number.
typedef struct { u8 wallet[32], request[32]; bool one; } permission; // one: all that are asked for in this way have the same number, so only one of them counts in each window
typedef struct { u8 source[32]; i64 seq; u32 max_ledger, inclusion_fee; const permission *by; u32 doubled; bool restore; } tx_params; // doubled: how often what it declares was. restore: with whatever it needs that is archived. See deliver()
enum { WINDOW = 8 };         // ledgers that a transaction is made for, see pick() in client.c. Validators remember 12

typedef struct { u32 instructions, write_bytes, disk_read_bytes, code_bytes; i64 fee; } tx_resources; // code_bytes: of code that RESTORE_BYTES has no room for. fee: whatever is not used up comes back
enum { RESTORE_BYTES = 4096, RESTORE_FEE = 30000000, RESTORE_WORK = 250 }; // what bringing entries back may take, on top of that. WORK: for each of code_bytes, because code that was archived is read anew

static const u8 *tx_envelope(const transaction *t) { return t->buf + 32; }
static usize tx_size(const transaction *t) { return t->w.len - 32; }

static void network_id(u8 out[32], const char *passphrase) { sha256(out, passphrase, str_len(passphrase)); }

enum { OP_PAYMENT = 1, OP_INVOKE_HOST_FUNCTION = 24, OP_EXTEND = 25, OP_RESTORE = 26 };

static i64 offer(const tx_params *p, i64 fee) { return (fee + p->restore * RESTORE_FEE) << p->doubled; }
static writer *tx_begin(transaction *t, const u8 network[32], const tx_params *p, i64 resource_fee, u32 op) {
    writer *w = &t->w;
    *w = (writer){.p = t->buf, .cap = sizeof t->buf};
    const i64 fee = offer(p, resource_fee) + p->inclusion_fee;
    if (resource_fee < 0 || fee > 0xffffffffll) w->bad = true;
    w_raw(w, network, 32);
    w_u32(w, 2);                  // ENVELOPE_TYPE_TX, in the envelope and in the signed bytes alike
    w_u32(w, 0);                  // source: a plain Ed25519 key
    w_raw(w, p->source, 32);
    w_u32(w, (u32)fee);
    w_u64(w, (u64)p->seq);
    w_u32(w, p->max_ledger ? 2 : 0); // no conditions, or the long form, where each one is optional
    if (p->max_ledger) {
        w_u32(w, 0);              // no time bounds, so nobody's clock matters
        w_u32(w, 1); w_u32(w, 0); w_u32(w, p->max_ledger);
        w_u32(w, 1); w_u64(w, 0); // the account's number may be anything from 0 up to seq
        w_u64(w, 0); w_u32(w, 0); // no minimum age, no minimum ledger gap
        w_u32(w, 0);              // no extra signers
    }
    w_u32(w, 0);                  // no memo
    w_u32(w, 1);                  // one operation
    w_u32(w, 0);                  // from the transaction's own source
    w_u32(w, op);
    return w;
}
static bool tx_sign(transaction *t, const keypair *k) {
    writer *w = &t->w;
    u8 sig[64];
    sha256(t->hash, t->buf, w->len);
    ed25519_sign(sig, k, t->hash, 32);
    w_u32(w, 1);
    w_raw(w, k->pub + 28, 4);     // hint: tells core which key to try
    w_var(w, sig, 64);
    return !w->bad;
}

// A plain payment between accounts. Only the tests want it: the simplest thing that can be sent twice.
static bool tx_pay(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const u8 dest[32], i64 stroops) {
    writer *w = tx_begin(t, network, p, 0, OP_PAYMENT);
    w_u32(w, 0); w_raw(w, dest, 32);
    w_u32(w, 0);                  // the native asset
    w_u64(w, (u64)stroops);
    w_u32(w, 0);
    return tx_sign(t, k);
}

// ---- contracts ---------------------------------------------------------------------------------

enum { KEY_ACCOUNT = 0, KEY_TRUSTLINE = 1, KEY_CONTRACT_DATA = 6, KEY_CONTRACT_CODE = 7 };
enum { SCV_BOOL = 0, SCV_VOID = 1, SCV_U32 = 3, SCV_U64 = 5, SCV_I128 = 10, SCV_BYTES = 13, SCV_SYMBOL = 15, SCV_VEC = 16, SCV_MAP = 17, SCV_ADDRESS = 18, SCV_INSTANCE_KEY = 20, SCV_NONCE_KEY = 21 };
enum { TEMPORARY = 0, PERSISTENT = 1 };

static void w_code_key(writer *w, const u8 wasm_hash[32]) { w_u32(w, KEY_CONTRACT_CODE); w_raw(w, wasm_hash, 32); }
static void w_contract(writer *w, const u8 id[32]) { w_u32(w, 1); w_raw(w, id, 32); }
typedef struct { bool is_contract; u8 key[32]; } holder;
static void w_holder(writer *w, const holder *h) { w_u32(w, SCV_ADDRESS); w_u32(w, h->is_contract); if (!h->is_contract) w_u32(w, 0); w_raw(w, h->key, 32); }
// The same with a number, which says who is meant if many share that address. Without one it is null. Only who gets a payment can have one, no balance does.
static void w_numbered(writer *w, const holder *h, const u64 *number) {
    if (!number) { w_holder(w, h); return; }
    w_u32(w, SCV_ADDRESS); w_u32(w, h->is_contract ? 5 : 2); w_u64(w, *number); w_raw(w, h->key, 32);
}
static void w_instance_key(writer *w, const u8 id[32]) {
    w_u32(w, KEY_CONTRACT_DATA); w_contract(w, id);
    w_u32(w, SCV_INSTANCE_KEY); w_u32(w, PERSISTENT);
}

// The ledger entries a transaction may touch. The network refuses a call that touches anything else, so this has to
// be known before the call runs.
typedef struct { u8 buf[2][2560]; writer keys[2]; u32 count[2]; } footprint; // [0] read only, [1] read and write
static void footprint_begin(footprint *f) { zero(f, sizeof *f); for (int i = 0; i < 2; i++) f->keys[i] = (writer){.p = f->buf[i], .cap = sizeof f->buf[i]}; }
static writer *footprint_add(footprint *f, bool write) { f->count[write]++; return &f->keys[write]; } // the caller writes one key

static const footprint *in_one_list(const footprint *f, bool write) {
    static footprint all;
    footprint_begin(&all);
    for (int i = 0; i < 2; i++) { w_raw(&all.keys[write], f->keys[i].p, f->keys[i].len); all.keys[write].bad |= f->keys[i].bad; all.count[write] += f->count[i]; }
    return &all;
}
// p->restore: says of every entry that can be archived that it may be, which brings back those that are and does nothing to the others. Restoring
// writes, so then all are in that list.
static void w_soroban_data(writer *w, const tx_params *p, const footprint *f, const tx_resources *r) {
    u32 archived[16], n = 0;
    const u32 more = p->restore ? RESTORE_BYTES + r->code_bytes : 0;
    if (p->restore) {
        f = in_one_list(f, true);
        reader keys = r_over(f->keys[1].p, f->keys[1].len);
        for (u32 i = 0; i < f->count[1] && !w->bad; i++) {
            const u8 *key = keys.p;
            walk(&keys, "L");
            if (keys.bad || n == countof(archived)) w->bad = true;
            else if (load32be(key) == KEY_CONTRACT_CODE || (load32be(key) == KEY_CONTRACT_DATA && load32be(keys.p - 4) == PERSISTENT)) archived[n++] = i;
        }
    }
    w_u32(w, 1); w_u32(w, p->restore); // Soroban data, and whether there is a list of archived entries: by their places among those it writes
    if (p->restore) { w_u32(w, n); for (u32 i = 0; i < n; i++) w_u32(w, archived[i]); }
    for (int i = 0; i < 2; i++) { w_u32(w, f->count[i]); w_raw(w, f->keys[i].p, f->keys[i].len); w->bad |= f->keys[i].bad; }
    w_u32(w, (r->instructions + (p->restore ? RESTORE_WORK * r->code_bytes : 0)) << p->doubled);
    w_u32(w, (r->disk_read_bytes + more) << p->doubled); // only accounts and the like, and what was archived: live contract state is in memory and is not counted
    w_u32(w, f->count[1] ? (r->write_bytes + more) << p->doubled : 0);
    w_u64(w, (u64)offer(p, r->fee));
}
static usize pad4(usize n) { return (n + 3) & ~(usize)3; }

static bool tx_upload(transaction *t, const u8 network[32], const tx_params *p, const keypair *k,
                      const u8 *wasm, usize n, u8 wasm_hash[32], tx_resources r) {
    sha256(wasm_hash, wasm, n);
    r.write_bytes = (u32)(100 + pad4(n)); // the exact size of the ledger entry this creates
    writer *w = tx_begin(t, network, p, r.fee, OP_INVOKE_HOST_FUNCTION);
    w_u32(w, 2); w_var(w, wasm, n);
    w_u32(w, 0);                  // no authorization entries
    footprint f;
    footprint_begin(&f);
    w_code_key(footprint_add(&f, true), wasm_hash);
    w_soroban_data(w, p, &f, &r);
    return tx_sign(t, k);
}

static void w_creation(writer *w, const u8 deployer[32], const u8 salt[32], const u8 wasm_hash[32], u32 argc, const writer *args) {
    w_u32(w, 0); w_u32(w, 0); w_u32(w, 0); w_raw(w, deployer, 32); // address preimage: an account and a salt
    w_raw(w, salt, 32);
    w_u32(w, 0); w_raw(w, wasm_hash, 32);
    w_u32(w, argc); w_raw(w, args->p, args->len); w->bad |= args->bad;
}
static holder account_of(const u8 key[32]) { holder h = {false, {0}}; copy(h.key, key, 32); return h; }
// The address of what somebody creates: an account, or a contract.
static void contract_id(u8 out[32], const u8 network[32], const holder *creator, const u8 salt[32]) {
    u8 b[112];
    writer w = {.p = b, .cap = sizeof b};
    w_u32(&w, 8); w_raw(&w, network, 32);
    w_u32(&w, 0); w_u32(&w, creator->is_contract); if (!creator->is_contract) w_u32(&w, 0);
    w_raw(&w, creator->key, 32); w_raw(&w, salt, 32);
    sha256(out, b, w.len);
}
// The contract through which other contracts can hold an asset of Stellar's. Its address comes from the asset, so nobody has to be asked for it.
static void asset_contract(u8 id[32], const u8 network[32], const u8 *asset, usize n) {
    u8 b[92];
    writer w = {.p = b, .cap = sizeof b};
    w_u32(&w, 8); w_raw(&w, network, 32); w_u32(&w, 1); w_raw(&w, asset, n);
    sha256(id, b, w.len);
}
static void xlm_contract(u8 id[32], const u8 network[32]) { asset_contract(id, network, (const u8[4]){0}, 4); }
// args: the constructor's, already encoded as SCVals.
static bool tx_create_contract(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const u8 wasm_hash[32],
                               const u8 salt[32], u32 argc, const writer *args, const footprint *f, tx_resources r) {
    writer *w = tx_begin(t, network, p, r.fee, OP_INVOKE_HOST_FUNCTION);
    w_u32(w, 3); w_creation(w, p->source, salt, wasm_hash, argc, args);
    w_u32(w, 1); w_u32(w, 0);     // the deployer must say so explicitly; the envelope's signature vouches for it
    w_u32(w, 2); w_creation(w, p->source, salt, wasm_hash, argc, args);
    w_u32(w, 0);                  // which calls nothing further
    w_soroban_data(w, p, f, &r);
    return tx_sign(t, k);
}

typedef struct invocation { const u8 *contract; const char *function; u32 argc; const writer *args; const struct invocation *inside; } invocation; // args: encoded SCVals. inside: a call that this one makes, if whoever agrees has to agree to that as well
static void w_invocation(writer *w, const invocation *i) {
    w_u32(w, 0);
    w_contract(w, i->contract); w_var(w, i->function, str_len(i->function)); w_u32(w, i->argc); w_raw(w, i->args->p, i->args->len);
    w->bad |= i->args->bad;
}
static void w_agreed(writer *w, const invocation *call) { w_invocation(w, call); w_u32(w, call->inside != null); if (call->inside) w_agreed(w, call->inside); } // what somebody agrees to: a call, and at most one inside it
// What a wallet signs is good by itself: anybody who sees it can deliver it in a transaction of their own. So a sequence number does not keep a payment from being made twice, and the permission's own number has to. It follows from
// what is asked for, the window and the owner's secret, and nothing else. However often a request is built again, and whoever
// sends it, in one window it is the same permission, which the network takes once. It ends with the window, before the next one
// can begin. Without the secret, somebody could guess a number, send junk with it, and have us believe that it was ours.
static u64 permission_number(const permission *by, u32 max_ledger) {
    u8 b[36], h[32];
    copy(b, by->request, 32); store32be(b + 32, max_ledger);
    sha256(h, b, 36);
    return load64be(h);
}

// agree: the contract asks the sender, who says yes to exactly this call.
static bool tx_invoke(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const invocation *call, bool agree,
                      const footprint *f, tx_resources r) {
    writer *w = tx_begin(t, network, p, r.fee, OP_INVOKE_HOST_FUNCTION);
    w_invocation(w, call);
    w_u32(w, agree);
    if (agree) { w_u32(w, 0); w_agreed(w, call); } // the 0: vouched for by the envelope's signature
    w_soroban_data(w, p, f, &r);
    return tx_sign(t, k);
}

// Contracts' entries are paid for until a certain ledger, and using them does not move it. After it they are archived: nothing
// is lost, but nothing can use them until somebody restores them. Anyone may pay for either, for anyone.
// ledgers 0 restores. Any other number keeps the entries alive for that many ledgers from now. Entries that do not need it are
// skipped, and so are those that do not exist, so there is nothing to find out first.
static bool tx_renew(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const footprint *f, u32 ledgers, tx_resources r) {
    writer *w = tx_begin(t, network, p, r.fee, ledgers ? OP_EXTEND : OP_RESTORE);
    w_u32(w, 0);
    if (ledgers) w_u32(w, ledgers);
    w_soroban_data(w, p, in_one_list(f, !ledgers), &r); // restoring writes, extending does not, whatever f says
    return tx_sign(t, k);
}
