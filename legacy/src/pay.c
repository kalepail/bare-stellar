// XLM in and out of contracts, and the wallets.
//
// Contracts cannot hold XLM the way accounts do. The network has a built-in contract for it, with a fixed address and the
// usual token functions, which keeps a balance entry for every contract that has some.

static bool parse_holder(holder *h, const char *s) {
    h->is_contract = s[0] == 'C';
    return strkey_decode(h->key, h->is_contract ? STRKEY_CONTRACT : STRKEY_ACCOUNT, s);
}

typedef struct { u8 b[128]; writer args; holder xlm; footprint f; tx_resources r; } transfer;
static void touch_balance(footprint *f, tx_resources *r, const u8 xlm[32], const holder *h) {
    writer *w = footprint_add(f, true);
    if (h->is_contract) {
        w_u32(w, KEY_CONTRACT_DATA); w_contract(w, xlm);
        w_u32(w, SCV_VEC); w_u32(w, 1); w_u32(w, 2); w_u32(w, SCV_SYMBOL); w_var(w, "Balance", 7); w_holder(w, h);
        w_u32(w, PERSISTENT);
        r->write_bytes += 224;
    } else {                      // accounts live on disk, so reading them is charged for. This is enough for 3 extra signers
        w_u32(w, KEY_ACCOUNT); w_u32(w, 0); w_raw(w, h->key, 32);
        r->write_bytes += 400; r->disk_read_bytes += 400;
    }
}
static void w_amount(writer *w, i64 stroops) { w_u32(w, SCV_I128); w_u64(w, 0); w_u64(w, (u64)stroops); }
// Everything about one payment that does not depend on who carries it out.
static bool transfer_begin(transfer *x, const u8 network[32], const holder *from, const holder *to, i64 stroops) {
    if (stroops < 0 || (from->is_contract == to->is_contract && equal(from->key, to->key, 32))) return false;
    zero(x, sizeof *x);
    x->args = (writer){.p = x->b, .cap = sizeof x->b};
    x->xlm.is_contract = true;
    xlm_contract(x->xlm.key, network);
    w_holder(&x->args, from); w_holder(&x->args, to); w_amount(&x->args, stroops);
    footprint_begin(&x->f);
    w_instance_key(footprint_add(&x->f, false), x->xlm.key);
    touch_balance(&x->f, &x->r, x->xlm.key, from); touch_balance(&x->f, &x->r, x->xlm.key, to);
    x->r.instructions = 550000; x->r.fee = 1000000; // about 390,000 are needed
    return true;
}
// From the sender's account to a contract.
static bool tx_pay_contract(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const holder *to, i64 stroops) {
    static transfer x;
    holder me = account_of(p->source);
    if (!transfer_begin(&x, network, &me, to, stroops)) return false;
    invocation call = {x.xlm.key, "transfer", 3, &x.args};
    return tx_invoke(t, network, p, k, &call, 1, true, &x.f, x.r);
}
// A wallet: a contract whose address follows from its owner's key, so there is nothing to remember. pq.c has both kinds.
typedef struct { const u8 *wasm; usize size; holder at; u8 code[32], salt[32]; const pq_key *q; } wallet;
static void wallet_of(wallet *m, const u8 network[32], int kind, const keypair *owner) {
    static pq_key q;
    m->wasm = kind == PQ_WALLET ? PQ : HASH; m->size = kind == PQ_WALLET ? sizeof PQ : sizeof HASH;
    sha256(m->code, m->wasm, m->size);
    pq_from_keypair(&q, kind, owner, m->salt);
    q.by.is_contract = m->at.is_contract = true;
    contract_id(q.by.key, network, &MADE_THE_MAKERS, m->code);
    contract_id(m->at.key, network, &q.by, m->salt);
    m->q = &q;
}
// The maker creates it, for anybody who asks, and asks nobody.
static bool tx_make_wallet(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const wallet *m) {
    static footprint f;
    u8 maker[32], b[128];
    writer args = {.p = b, .cap = sizeof b};
    footprint_begin(&f);
    w_code_key(footprint_add(&f, false), m->code);
    w_instance_key(footprint_add(&f, true), m->at.key);
    sha256(maker, MAKER, sizeof MAKER);
    if (m->q->kind == HASH_WALLET) w_code_key(footprint_add(&f, false), maker); // the other one's maker has the same code as the wallet
    w_instance_key(footprint_add(&f, false), m->q->by.key);
    w_holder(&args, &MADE_THE_MAKERS); w_u32(&args, SCV_BYTES); w_var(&args, m->code, 32); w_u32(&args, SCV_BYTES); w_var(&args, m->salt, 32);
    return tx_invoke(t, network, p, k, &(invocation){m->q->by.key, "", 3, &args}, 1, false, &f, (tx_resources){.instructions = 700000, .write_bytes = 104, .fee = 1000000});
}
// The sender sends call[0], and a wallet that is asked agrees to it and to the others inside it. That is a permission with a
// number that was never used before, signed by the owner, who can be somebody else. What is signed has the wallet's address in it.
static void permission_of(permission *by, const wallet *m, const invocation *call, u32 calls) {
    static u8 b[TX_CAP];
    writer w = {.p = b, .cap = sizeof b};
    copy(by->wallet, m->at.key, 32);
    w_agreed(&w, call, calls);
    hmac256(by->request, m->q->seed, "bare permission", 15, b, w.len);
}
static bool tx_invoke_from(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const wallet *m, const invocation *call, u32 calls,
                           const footprint *touched, tx_resources r) {
    static footprint f;
    static u8 b[TX_CAP];
    u8 payload[32];
    permission by;
    permission_of(&by, m, call, calls);
    u64 number = permission_number(&by, p->max_ledger);
    u32 last = p->max_ledger - 1;
    writer asked = {.p = b, .cap = sizeof b}, *w;
    footprint_begin(&f);
    for (int i = 0; i < 2; i++) { w_raw(&f.keys[i], touched->keys[i].p, touched->keys[i].len); f.keys[i].bad |= touched->keys[i].bad; f.count[i] = touched->count[i]; }
    w_code_key(footprint_add(&f, false), m->code);
    w_instance_key(footprint_add(&f, false), m->at.key);
    w = footprint_add(&f, true);           // the network remembers the number until the permission expires
    w_u32(w, KEY_CONTRACT_DATA); w_contract(w, m->at.key); w_u32(w, SCV_NONCE_KEY); w_u64(w, number); w_u32(w, TEMPORARY);
    r.write_bytes += 72;
    w_u32(&asked, 10); w_raw(&asked, network, 32); w_u64(&asked, number); w_u32(&asked, last); w_contract(&asked, m->at.key); w_agreed(&asked, call, calls);
    sha256(payload, asked.p, asked.len);
    w = tx_begin(t, network, p, r.fee, OP_INVOKE_HOST_FUNCTION);
    w_invocation(w, call);
    w_u32(w, 1); w_u32(w, 2); w_contract(w, m->at.key); w_u64(w, number); w_u32(w, last); // one permission, of the kind that covers the address
    u32 work = w_given(w, m->q, payload);
    if (!work) return false;
    r.instructions += work;
    w_agreed(w, call, calls);
    w_soroban_data(w, &f, &r);
    return !asked.bad && tx_sign(t, k);
}
static bool tx_pay_from(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const wallet *m, const holder *to, i64 stroops) {
    static transfer x;
    return transfer_begin(&x, network, &m->at, to, stroops) && tx_invoke_from(t, network, p, k, m, &(invocation){x.xlm.key, "transfer", 3, &x.args}, 1, &x.f, x.r);
}
// Everything a wallet needs in order to keep working: its code, itself, and its XLM.
static void wallet_entries(footprint *f, const u8 network[32], const wallet *m) {
    u8 xlm[32];
    tx_resources r = {0};
    xlm_contract(xlm, network);
    footprint_begin(f);
    w_code_key(footprint_add(f, false), m->code);
    w_instance_key(footprint_add(f, false), m->at.key);
    touch_balance(f, &r, xlm, &m->at);
}
