// The client of pq.wat and maker.wat, all of it that is its own. src/core.c does the rest. test.py attacks all three.
//
// The wallet has no function for paying. The asset contract asks it, and it wants an ML-DSA-65 signature by one of its keys over exactly
// that call. Its address stands for its code and its first key, because the maker, which creates it, does nothing else. So money can
// arrive before the wallet exists, and nobody can take its place. The keys can change later, the address does not.
#include "../src/core.c"

// The bytes and not the sources are the contracts: their addresses follow from the hashes.
static const u8 PQ[209] = {
    0, 97, 115, 109, 1, 0, 0, 0, 1, 31, 5, 96, 3, 126, 126, 126, 1, 126, 96, 4, 126, 126, 126, 126, 1, 126, 96, 2, 126, 126,
    1, 126, 96, 1, 126, 1, 126, 96, 0, 1, 126, 2, 43, 7, 1, 99, 1, 66, 0, 1, 1, 108, 1, 95, 0, 0, 1, 108, 1, 49, 0, 2, 1,
    109, 1, 49, 0, 2, 1, 99, 1, 95, 0, 3, 1, 97, 1, 48, 0, 3, 1, 120, 1, 55, 0, 4, 3, 3, 2, 3, 0, 7, 35, 3, 13, 95, 95, 99,
    111, 110, 115, 116, 114, 117, 99, 116, 111, 114, 0, 1, 0, 0, 7, 12, 95, 95, 99, 104, 101, 99, 107, 95, 97, 117, 116, 104,
    0, 8, 10, 47, 2, 12, 0, 16, 6, 16, 5, 32, 0, 66, 2, 16, 1, 11, 32, 0, 32, 1, 66, 2, 16, 3, 34, 2, 32, 0, 32, 1, 66, 0,
    16, 3, 66, 2, 66, 2, 16, 2, 32, 2, 16, 4, 16, 3, 16, 0, 11, 0, 30, 17, 99, 111, 110, 116, 114, 97, 99, 116, 101, 110,
    118, 109, 101, 116, 97, 118, 48, 0, 0, 0, 0, 0, 0, 0, 30, 0, 0, 0, 0,
};
static const u8 MAKER[123] = {
    0, 97, 115, 109, 1, 0, 0, 0, 1, 20, 3, 96, 4, 126, 126, 126, 126, 1, 126, 96, 2, 126, 126, 1, 126, 96, 1, 126, 1, 126, 2,
    25, 4, 1, 108, 1, 101, 0, 0, 1, 98, 1, 95, 0, 2, 1, 98, 1, 101, 0, 1, 1, 99, 1, 95, 0, 2, 3, 2, 1, 0, 7, 4, 1, 0, 0, 4,
    10, 22, 1, 20, 0, 32, 0, 32, 1, 32, 2, 16, 1, 32, 1, 16, 2, 16, 3, 32, 2, 16, 0, 11, 0, 30, 17, 99, 111, 110, 116, 114,
    97, 99, 116, 101, 110, 118, 109, 101, 116, 97, 118, 48, 0, 0, 0, 0, 0, 0, 0, 30, 0, 0, 0, 0,
};
static const u8 TOKEN[32] = { // SHA-256 of coins/coins.wasm, OpenZeppelin's token. Anybody can put it on a network, as pq/testnet.py does
    84, 90, 154, 70, 186, 125, 30, 167, 71, 69, 43, 42, 134, 184, 12, 121, 225, 199, 230, 110, 45, 14, 228, 247, 35, 198, 96, 35, 238, 189, 15, 159};
enum { TOKEN_BYTES = 17739 };
// Soroswap's exchange on testnet, for XLM and Circle's test USDC: the router, which is asked, and the pool, which has the money, each with the SHA-256 of
// its code. After a reset they are others, see spec/19. https://github.com/soroswap/core/blob/main/public/testnet.contracts.json
static const u8 ROUTER[32] = { // CCJUD55AG6W5HAI5LRVNKAE5WDP5XGZBUDS5WNTIVDU7O264UZZE7BRD
    147, 65, 247, 160, 55, 173, 211, 129, 29, 92, 106, 213, 0, 157, 176, 223, 219, 155, 33, 160, 229, 219, 54, 104, 168,
    233, 247, 107, 220, 166, 114, 79};
static const u8 ROUTER_CODE[32] = {
    75, 149, 187, 249, 202, 236, 44, 110, 0, 199, 134, 245, 60, 95, 57, 44, 47, 205, 184, 67, 90, 192, 168, 98, 171, 94,
    6, 69, 235, 101, 130, 76};
static const holder POOL = {true, { // CCBX3NZTCQLQFSPG7HBOKL4P2RVPOPVFHDNRTOSCCJWBTPL2GHEH7RQS
    131, 125, 183, 51, 20, 23, 2, 201, 230, 249, 194, 229, 47, 143, 212, 106, 247, 62, 165, 56, 219, 25, 186, 66, 18,
    108, 25, 189, 122, 49, 200, 127}};
static const u8 POOL_CODE[32] = {
    132, 71, 82, 94, 221, 98, 247, 47, 250, 245, 33, 54, 53, 128, 52, 101, 126, 160, 81, 26, 143, 236, 28, 208, 235, 222,
    100, 159, 134, 204, 164, 100};
static const char USDC[] = "USDC:GBBD47IF6LWK7P7MDEVSCWR7DPUWV3NY3DTQEVFL4NAT4AQH3ZLLFLA5";
enum { SWAP_BYTES = 34199 + 27692 };
static const holder MADE_THE_MAKER = {false, { // the account that created it, GBU3VYB3TDQXFQZGB5YGIBP4YCHDMZFWVDIY2NSNQO7UVF5DRZPK3VQI. It has no power over it
    105, 186, 224, 59, 152, 225, 114, 195, 38, 15, 112, 100, 5, 252, 192, 142, 54, 100, 182, 168, 209, 141, 54, 77, 131, 191, 74, 151, 163, 142, 94, 173}};
// How many instructions a call may use is only a first guess, about twice what it takes today, because validators change their prices. deliver()
// doubles it if it was too little, and the fee with it, because rent changes too. 10,000 instructions cost 3 stroops, used or not. What is not used of the rest of the fee comes back.
enum { ASK_WORK = 6500000, FUND_WORK = 400000, MAKE_WORK = 900000, TOKEN_WORK = 2200000, SWAP_WORK = 5000000, FEE = 1000000 };
enum { MANY = 8 };                // keys that this program lets a wallet have. The contract takes more

// The keys that count, as the wallet keeps them: a map, and under the SHA-256 of each key nothing. In order, and each only once.
static bool after(const u8 *a, const u8 *b) { int i = 0; while (i < 31 && a[i] == b[i]) i++; return a[i] > b[i]; }
static bool w_keys(writer *w, u8 ids[][32], u32 n) {
    for (u32 i = 1; i < n; i++) for (u32 k = i; k && !after(ids[k], ids[k - 1]); k--) {
        u8 x[32]; copy(x, ids[k], 32); copy(ids[k], ids[k - 1], 32); copy(ids[k - 1], x, 32);
        if (equal(ids[k], ids[k - 1], 32)) return false;
    }
    w_u32(w, SCV_MAP); w_u32(w, 1); w_u32(w, n);
    for (u32 i = 0; i < n; i++) { w_u32(w, SCV_BYTES); w_var(w, ids[i], 32); w_u32(w, SCV_BYTES); w_u32(w, 0); }
    return true;
}
// The key that signs for a wallet, made from the secret key in that file.
static void owner_key(mldsa_key *key, const char *file) {
    keypair k; u8 a[32];
    load_key(&k, file);
    hmac256(a, k.seed, "bare ML-DSA-65", 14, null, 0); mldsa_from_seed(key, a);
    wipe(a, sizeof a); wipe(&k, sizeof k);
}
// Where the maker puts a contract: it depends on the code and on what the constructor gets.
static void made_at(holder *at, const u8 network[32], const holder *maker, const u8 *made, usize n, const u8 code[32]) {
    u8 salt[32]; sha256_ctx s;
    sha256_init(&s); sha256_update(&s, made, n); sha256_update(&s, code, 32); sha256_final(&s, salt);
    at->is_contract = true; contract_id(at->key, network, maker, salt);
}
// owner: the key file. id: what the wallet knows this key by. made: what its constructor gets, if this is its first key. Otherwise it was told where it is.
typedef struct { const char *owner; u8 code[32], id[32], made[80]; bool first; holder maker, at; } wallet;
static void wallet_of(wallet *m, const u8 network[32], const char *owner, const u8 *at) {
    static mldsa_key key;
    u8 a[32], ids[1][32];
    writer w = {.p = m->made, .cap = sizeof m->made};
    m->owner = owner;
    owner_key(&key, owner); sha256(m->id, key.pub, sizeof key.pub); wipe(&key, sizeof key);
    sha256(m->code, PQ, sizeof PQ);
    m->maker.is_contract = m->at.is_contract = true; m->first = !at;
    sha256(a, MAKER, sizeof MAKER); contract_id(m->maker.key, network, &MADE_THE_MAKER, a);
    copy(ids[0], m->id, 32);
    w_u32(&w, SCV_VEC); w_u32(&w, 1); w_u32(&w, 3); w_u32(&w, SCV_VOID); w_keys(&w, ids, 1); w_u32(&w, SCV_VOID);
    if (at) copy(m->at.key, at, 32); else made_at(&m->at, network, &m->maker, m->made, sizeof m->made, m->code);
}

// ---- what can be paid with -------------------------------------------------------------------------------------------

// Which entries a payment touches has to be known beforehand, so it has to be known how a token keeps its balances. These three are:
// XLM. Any other asset of Stellar's: it has an issuer. And the token in coins/, which the wallet owns if the maker made it for the wallet.
typedef struct { enum { XLM = KEY_ACCOUNT, ASSET = KEY_TRUSTLINE, OURS } kind; holder at; u8 asset[52], made[52]; usize size; } token; // asset: its type, code and issuer. made: what the constructor of the wallet's own got
static void token_xlm(token *t, const u8 network[32]) { *t = (token){.kind = XLM, .at.is_contract = true, .size = 4}; xlm_contract(t->at.key, network); }
static void token_own(token *t, const u8 network[32], const wallet *m) {
    *t = (token){.kind = OURS};
    writer w = {.p = t->made, .cap = sizeof t->made};
    w_u32(&w, SCV_VEC); w_u32(&w, 1); w_u32(&w, 1); w_holder(&w, &m->at);
    made_at(&t->at, network, &m->maker, t->made, w.len, TOKEN);
}
// CODE:ISSUER, or the address of a token made of the contract in coins/, or own.
static bool token_of(token *t, const u8 network[32], const wallet *m, const char *s) {
    usize n = 0;
    if (str_eq(s, "own")) { token_own(t, network, m); return true; }
    while (s[n] && s[n] != ':') n++;
    *t = (token){.kind = s[n] ? ASSET : OURS, .at.is_contract = true};
    if (!s[n]) return strkey_decode(t->at.key, STRKEY_CONTRACT, s);
    for (usize i = 0; i < n; i++) if (!((s[i] | 32) >= 'a' && (s[i] | 32) <= 'z') && !(s[i] >= '0' && s[i] <= '9')) return false;
    if (!n || n > 12) return false;
    const usize room = n > 4 ? 12 : 4;                         // the code, filled up with zeros
    t->size = 8 + room + 32; t->asset[3] = n > 4 ? 2 : 1; copy(t->asset + 4, s, n);
    if (!strkey_decode(t->asset + 8 + room, STRKEY_ACCOUNT, s + n + 1)) return false;
    asset_contract(t->at.key, network, t->asset, t->size);
    return true;
}
static const u8 *issuer_of(const token *t) { return t->asset + t->size - 32; }

// ---- what the wallet is asked: a payment, or to take other keys --------------------------------------------------------

typedef struct { const wallet *m; token what; holder from, to; bool mint, swap; u8 b[MANY * 48 + 12], c[128]; writer args, paid; invocation call, pays; permission by; } request; // by: what the owner agrees to, see permission_number
static bool ask(request *x, const u8 *contract, const char *function, u32 argc, bool one) {
    static u8 b[1024];
    writer w = {.p = b, .cap = sizeof b}; keypair k;
    x->call = (invocation){contract, function, argc, &x->args, x->swap ? &x->pays : null};
    w_agreed(&w, &x->call);
    load_key(&k, x->m->owner); hmac256(x->by.request, k.seed, "bare permission", 15, b, one ? 0 : w.len); wipe(&k, sizeof k);
    copy(x->by.wallet, x->m->at.key, 32); x->by.one = one;
    return !w.bad;
}
static bool payment_of(request *x, const token *what, const wallet *m, const holder *from, const holder *to, const u64 *number, i64 amount) { // number: see w_numbered
    if (amount <= 0 || (from->is_contract == to->is_contract && equal(from->key, to->key, 32))) return false;
    *x = (request){.m = m, .what = *what, .from = *from, .to = *to};
    x->args = (writer){.p = x->b, .cap = sizeof x->b};
    w_holder(&x->args, from); w_numbered(&x->args, to, number); w_u32(&x->args, SCV_I128); w_u64(&x->args, 0); w_u64(&x->args, (u64)amount);
    return ask(x, x->what.at.key, "transfer", 3, false);
}
// More of the wallet's own token, for the wallet, which has to agree because it is the owner.
static bool mint_of(request *x, const token *own, const wallet *m, i64 amount) {
    if (amount <= 0) return false;
    *x = (request){.m = m, .what = *own, .to = m->at, .mint = true};
    x->args = (writer){.p = x->b, .cap = sizeof x->b};
    w_holder(&x->args, &m->at); w_u32(&x->args, SCV_I128); w_u64(&x->args, 0); w_u64(&x->args, (u64)amount);
    return ask(x, x->what.at.key, "mint", 2, false);
}
// The wallet's XLM for USDC, at least that much of it. The router takes the XLM out of the wallet, so the owner agrees to that payment inside the call.
static bool swap_of(request *x, const token *xlm, const token *usdc, const wallet *m, i64 amount, i64 least) {
    if (amount <= 0 || least <= 0) return false;
    *x = (request){.m = m, .what = *usdc, .from = POOL, .to = m->at, .swap = true};
    x->args = (writer){.p = x->b, .cap = sizeof x->b}; x->paid = (writer){.p = x->c, .cap = sizeof x->c};
    writer *w = &x->args;
    w_u32(w, SCV_I128); w_u64(w, 0); w_u64(w, (u64)amount); w_u32(w, SCV_I128); w_u64(w, 0); w_u64(w, (u64)least);
    w_u32(w, SCV_VEC); w_u32(w, 1); w_u32(w, 2); w_holder(w, &xlm->at); w_holder(w, &usdc->at);
    w_holder(w, &m->at); w_u32(w, SCV_U64); w_u64(w, ~0ull);   // any time will do, because the permission has an end of its own
    w = &x->paid;
    w_holder(w, &m->at); w_holder(w, &POOL); w_u32(w, SCV_I128); w_u64(w, 0); w_u64(w, (u64)amount);
    x->pays = (invocation){xlm->at.key, "transfer", 3, &x->paid, null};
    return ask(x, ROUTER, "swap_exact_tokens_for_tokens", 5, false);
}
// From now on the key that signs this and those in others, up to MANY - 1, and no more. The one that signs stays, whatever is asked for,
// and it has just shown that somebody has it. So this program cannot lock a wallet, however wrong the others are.
// Of all the changes that this key signs in one window, only one can count. Otherwise somebody who held one back could undo the next with it.
static bool keys_of(request *x, const wallet *m, u8 others[][32], u32 n) {
    u8 ids[MANY][32];
    if (n >= MANY) return false;
    *x = (request){.m = m};
    x->args = (writer){.p = x->b, .cap = sizeof x->b};
    copy(ids[0], m->id, 32); copy(ids[1], others, n * 32);
    return w_keys(&x->args, ids, n + 1) && ask(x, m->at.key, "", 1, true);
}
// The same as one that somebody knows of, on purpose. after: the ledger with that one. So this has a number of its own, and sent again with the
// same ledger it is still only one.
static void once_more(permission *by, u64 after) {
    u8 b[40];                                                  // 4 more than permission_number has
    copy(b, by->request, 32); store64be(b + 32, after);
    sha256(by->request, b, 40);
}
static void touch_balance(footprint *f, tx_resources *r, const token *t, const holder *h) {
    const bool issuer = t->kind == ASSET && !h->is_contract && equal(h->key, issuer_of(t), 32);
    if (issuer) return;                                        // it has no entry for its own asset. What it gets back is gone
    writer *w = footprint_add(f, true);
    if (h->is_contract || t->kind == OURS) {                   // Stellar's contract and OpenZeppelin's keep it under the same name
        w_u32(w, KEY_CONTRACT_DATA); w_contract(w, t->at.key);
        w_u32(w, SCV_VEC); w_u32(w, 1); w_u32(w, 2); w_u32(w, SCV_SYMBOL); w_var(w, "Balance", 7);
        w_holder(w, h);
        w_u32(w, PERSISTENT);
        r->write_bytes += 224;
    } else { // on disk, so reading it is charged for. Enough for 3 extra signers
        w_u32(w, t->kind); w_u32(w, 0); w_raw(w, h->key, 32);
        if (t->kind == ASSET) w_raw(w, t->asset, t->size);
        r->write_bytes += 400; r->disk_read_bytes += 400;
    }
}
// All that a payment touches, or a mint, but for what the wallet itself needs.
static void touch_token(footprint *f, tx_resources *r, const request *x) {
    const token *t = &x->what;
    w_instance_key(footprint_add(f, false), t->at.key);
    if (t->kind == OURS) { w_code_key(footprint_add(f, false), TOKEN); r->code_bytes = TOKEN_BYTES; }
    if (!x->mint) touch_balance(f, r, t, &x->from);
    touch_balance(f, r, t, &x->to);
    if (t->kind == ASSET && x->to.is_contract) {               // whoever has none yet gets an entry, and the issuer's account says of what kind
        writer *w = footprint_add(f, false);
        w_u32(w, KEY_ACCOUNT); w_u32(w, 0); w_raw(w, issuer_of(t), 32);
        r->disk_read_bytes += 400;
    }
}
// A swap is two payments, and what makes them: XLM to the pool, and from there what it is given for it.
static void touch_swap(footprint *f, tx_resources *r, const request *x, const u8 network[32]) {
    request pays = {.from = x->to, .to = x->from}; token_xlm(&pays.what, network);
    touch_token(f, r, &pays); touch_token(f, r, x);
    w_instance_key(footprint_add(f, false), ROUTER); w_code_key(footprint_add(f, false), ROUTER_CODE);
    w_instance_key(footprint_add(f, true), POOL.key); w_code_key(footprint_add(f, false), POOL_CODE); // the pool keeps what it has with its instance
    r->instructions += SWAP_WORK; r->write_bytes += 1000; r->code_bytes = SWAP_BYTES;
}

// What the wallet is given to look at, for something with this hash: a map. false: the signature, void: the key.
static bool w_given(writer *w, const wallet *m, const u8 hash[32]) {
    static u8 sig[MLDSA_SIGNATURE]; static mldsa_key key;
    u8 msg[34] = {0, 0}, random[32], id[32];                   // no context
    copy(msg + 2, hash, 32);
    if (!sys_random(random, 32)) return false;
    owner_key(&key, m->owner); mldsa_sign(sig, &key, msg, sizeof msg, random); wipe(random, sizeof random);
    wipe(&key.key, sizeof key - sizeof key.pub);               // all but the public key
    sha256(id, key.pub, sizeof key.pub);
    w_u32(w, SCV_MAP); w_u32(w, 1); w_u32(w, 2);
    w_u32(w, SCV_BOOL); w_u32(w, 0); w_u32(w, SCV_BYTES); w_var(w, sig, sizeof sig);
    w_u32(w, SCV_VOID); w_u32(w, SCV_BYTES); w_var(w, key.pub, sizeof key.pub);
    return equal(id, m->id, 32) && mldsa_verify(sig, key.pub, msg, sizeof msg); // a signature from a computer that made a mistake can give the key away
}

// ---- the transactions ------------------------------------------------------------------------------------------------

// To the wallet. The payer only sends it. What the owner signs has the wallet's address in it, a number that works once, and an end.
static bool tx_ask(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f;
    static u8 b[1024];
    const request *x = what; const wallet *m = x->m;
    const bool keys = x->call.contract == m->at.key;
    const u64 number = permission_number(&x->by, p->max_ledger);
    const u32 last = p->max_ledger - 1;
    tx_resources r = {.instructions = ASK_WORK, .write_bytes = 72, .fee = FEE};
    u8 hash[32];
    writer s = {.p = b, .cap = sizeof b}, *w;

    footprint_begin(&f);
    w_code_key(footprint_add(&f, false), m->code); w_instance_key(footprint_add(&f, keys), m->at.key);
    if (keys) r.write_bytes += 112 + x->args.len, r.instructions += 1000 * x->args.len;
    else if (x->swap) { touch_swap(&f, &r, x, network); r.fee += p->restore * 500 * SWAP_BYTES; } // so much code costs more rent. Declaring twice as much instead would be more than a transaction may write
    else touch_token(&f, &r, x);
    w = footprint_add(&f, true);                               // the network remembers the number until the permission expires
    w_u32(w, KEY_CONTRACT_DATA); w_contract(w, m->at.key); w_u32(w, SCV_NONCE_KEY); w_u64(w, number); w_u32(w, TEMPORARY);

    w_u32(&s, 10); w_raw(&s, network, 32); w_u64(&s, number); w_u32(&s, last); w_contract(&s, m->at.key); w_agreed(&s, &x->call);
    sha256(hash, b, s.len);

    w = tx_begin(t, network, p, r.fee, OP_INVOKE_HOST_FUNCTION);
    w_invocation(w, &x->call);
    w_u32(w, 1); w_u32(w, 2); w_contract(w, m->at.key); w_u64(w, number); w_u32(w, last); // one permission, of the kind that covers the address
    if (s.bad || !w_given(w, m, hash)) return false;
    w_agreed(w, &x->call);
    w_soroban_data(w, p, &f, &r);
    return tx_sign(t, payer);
}
// From the payer's account.
static bool tx_fund(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f;
    const request *x = what;
    tx_resources r = {.instructions = FUND_WORK, .fee = FEE};
    footprint_begin(&f);
    touch_token(&f, &r, x);
    return tx_invoke(t, network, p, payer, &x->call, true, &f, r);
}
// The maker creates these for anybody who asks.
static bool make(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const wallet *m, const token *own) {
    static footprint f;
    const u8 *code = own ? TOKEN : m->code;
    u8 b[256], h[32];
    writer args = {.p = b, .cap = sizeof b};
    sha256(h, MAKER, sizeof MAKER);
    footprint_begin(&f);
    w_code_key(footprint_add(&f, false), code); w_code_key(footprint_add(&f, false), h); w_instance_key(footprint_add(&f, false), m->maker.key);
    w_instance_key(footprint_add(&f, true), own ? own->at.key : m->at.key);
    w_holder(&args, &m->maker); w_u32(&args, SCV_BYTES); w_var(&args, code, 32); if (own) w_raw(&args, own->made, sizeof own->made); else w_raw(&args, m->made, sizeof m->made);
    w_u32(&args, SCV_VOID);
    return tx_invoke(t, network, p, payer, &(invocation){m->maker.key, "", 4, &args, null}, false, &f, (tx_resources){.instructions = own ? TOKEN_WORK : MAKE_WORK, .write_bytes = own ? 296 : 172, .code_bytes = own ? TOKEN_BYTES : 0, .fee = FEE});
}
static bool tx_make(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) { const wallet *m = what; return m->first && make(t, network, p, payer, m, null); }
static bool tx_token(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) { const request *x = what; return make(t, network, p, payer, x->m, &x->what); }
// By MADE_THE_MAKER: the maker once for each network, and the wallet's code once for each version of it.
typedef struct { const u8 *p; usize len; } code;
static bool tx_code(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    const code *c = what; u8 hash[32];
    return tx_upload(t, network, p, payer, c->p, c->len, hash, (tx_resources){.instructions = 1500000 + 900 * (u32)c->len, .fee = 10000000 + 600 * (i64)c->len});
}
static bool tx_maker(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f;
    const wallet *m = what; u8 h[32];
    sha256(h, MAKER, sizeof MAKER);
    footprint_begin(&f);
    w_code_key(footprint_add(&f, false), h); w_instance_key(footprint_add(&f, true), m->maker.key);
    return tx_create_contract(t, network, p, payer, h, h, 0, &(writer){0}, &f, (tx_resources){.instructions = 1000000, .write_bytes = 104, .fee = 5000000});
}
// The code, the wallet and its XLM. Or, for new wallets and tokens, all the code and the maker. days 0 brings back what was archived.
typedef struct { const wallet *m; token xlm; u32 days; bool maker; } renewal;
static bool tx_keep(transaction *t, const u8 network[32], const tx_params *p, const keypair *payer, const void *what) {
    static footprint f;
    const renewal *x = what;
    tx_resources r = {0};
    const u32 back = 4096 + (x->maker ? TOKEN_BYTES : 0);
    footprint_begin(&f);
    w_code_key(footprint_add(&f, false), x->m->code); w_instance_key(footprint_add(&f, false), x->maker ? x->m->maker.key : x->m->at.key);
    if (x->maker) { u8 h[32]; sha256(h, MAKER, sizeof MAKER); w_code_key(footprint_add(&f, false), h); w_code_key(footprint_add(&f, false), TOKEN); } else touch_balance(&f, &r, &x->xlm, &x->m->at);
    return tx_renew(t, network, p, payer, &f, x->days ? x->days * 17280 - 1 : 0,
                    x->days ? (tx_resources){.fee = 10000000 + (x->maker ? 2500000 : 500000) * (i64)x->days} : (tx_resources){.disk_read_bytes = back, .write_bytes = back, .fee = RESTORE_FEE});
}

#ifndef TESTING
static const struct { const char *name, *takes; int words, more; bool owner; const char *about; } COMMANDS[] = {
    {"keygen", "KEYFILE [WALLET]", 1, 1, false, "make a key, in a new file. With WALLET, for one that exists"},
    {"address", "KEYFILE [TOKEN]", 1, 1, false, "the account that pays the fees, the key, and the wallet. Money can arrive before the wallet exists"},
    {"wallet", "KEYFILE [OWNER]", 1, 1, true, "create it"},
    {"fund", "KEYFILE STROOPS [OWNER]", 2, 1, true, "from the account to the wallet"},
    {"pay", "KEYFILE ADDRESS STROOPS [OWNER]", 3, 1, true, "from the wallet to an account or a contract"},
    {"send", "KEYFILE TOKEN ADDRESS AMOUNT [OWNER]", 4, 1, true, "the same with another token, in its smallest unit"},
    {"swap", "KEYFILE STROOPS LEAST [OWNER]", 3, 1, true, "the wallet's XLM for test USDC on Soroswap, at least that much in its smallest unit"},
    {"token", "KEYFILE [OWNER]", 1, 1, true, "make a token of the wallet's own, once"},
    {"mint", "KEYFILE AMOUNT [OWNER]", 2, 1, true, "make more of it"},
    {"allow", "KEYFILE [KEY ...]", 1, MANY - 1, false, "from now on the wallet obeys this key and these, and no others"},
    {"renew", "KEYFILE DAYS [OWNER]", 2, 1, true, "keep the wallet for 1 to 180 days from now, or bring it back"},
    {"result", "LEDGER HEADER-HASH TX-HASH", 3, 0, false, "prove what came of a transaction. The command that sent it said what to put here"},
    {"moved", "ADDRESS FIRST LAST [ASSET]", 3, 1, false, "prove what was paid to and from an address in the ledgers of the last minutes, in XLM or that"},
    {"maker", "KEYFILE [DAYS]", 1, 1, false, "once for each network, before any wallet. With DAYS, keep it, or bring it back"},
};
static void usage(usize i) {
    print("pq "); print(COMMANDS[i].name); print(&"        "[str_len(COMMANDS[i].name)]); print(COMMANDS[i].takes);
    print(&"                                      "[str_len(COMMANDS[i].takes)]); print(COMMANDS[i].about); print("\n");
}
static int help(const char *cmd) {
    if (*cmd) { print("there is no command "); print(cmd); print("\n\n"); }
    print("pq: a wallet on Stellar's testnet that obeys ML-DSA-65 keys, one or more\n\n");
    for (usize i = 0; i < countof(COMMANDS); i++) { print("  "); usage(i); }
    print("\nOWNER is another key file, whose wallet it is. Then KEYFILE only sends and pays the fee.\n"
          "TOKEN is CODE:ISSUER for any asset on Stellar, or the address of a token made of the contract in coins/, or own. With address, it says where that is.\n"
          "KEY is what address says about another key file, X and 55 more characters. Make that one with WALLET, and it is a backup.\n"
          "10,000,000 stroops are 1 XLM.\n"
          "Repeating a command within 30 seconds of its last try never does it twice. Later it is a new one.\n"
          "To pay, send, swap or mint the same again at once, add: after LEDGER, the one that the last was included in.\n"
          "It ends with 0 if all worked, 1 if not, 2 if it was not understood, and 3 if that is not known: look before you repeat it.\n");
    return 2;
}
// The second line of a key file, if there is one: the wallet that the key is for. Without it, it is the wallet that follows from the key.
static bool told(u8 at[32], const char *path) {
    u8 text[120];
    i64 n = read_file(path, text, sizeof text - 1), i = 56;
    while (i < n && text[i] <= ' ') i++;
    const bool more = i < n;
    text[more && i + 56 < n ? i + 56 : n < 0 ? 0 : n] = 0;
    if (more && !strkey_decode(at, STRKEY_CONTRACT, (char *)text + i)) die("the second line of that key file is not the address of a wallet");
    wipe(text, sizeof text);
    return more;
}
ENTRY {
    static wallet m; static request x; static token what;
    static const char NO_TOKEN[] = "TOKEN is CODE:ISSUER, or the address of a token, C and 55 more characters, or own";
    const char *cmd = argc > 1 ? argv[1] : "";
    u8 net[32], at[32];
    u64 n = 0, after = 0;
    keypair k;                                                 // of the account that pays the fees
    usize i = 0;
    while (i < countof(COMMANDS) && !str_eq(cmd, COMMANDS[i].name)) i++;
    if (i == countof(COMMANDS)) return help(cmd);
    const int words = 2 + COMMANDS[i].words;
    const bool again = str_eq(cmd, "pay") || str_eq(cmd, "send") || str_eq(cmd, "swap") || str_eq(cmd, "mint");
    if (again && argc > words + 1 && str_eq(argv[argc - 2], "after")) {
        if (!parse_u64(&after, argv[argc - 1]) || !after || after >> 32) die("after LEDGER: the number of the one that the last was included in");
        argc -= 2;
    }
    if (argc < words || argc > words + COMMANDS[i].more) { print("it is "); usage(i); return 2; }
    if (str_eq(cmd, "result")) return result(argv[2], argv[3], argv[4]);
    network_id(net, ON->passphrase);
    if (str_eq(cmd, "moved")) {
        token_xlm(&what, net);
        if (argc > words && (!token_of(&what, net, &m, argv[words]) || what.kind != ASSET)) die("ASSET is CODE:ISSUER");
        static char code[13];                                  // it ends with a zero, whatever its length
        if (argc > words) { copy(code, what.asset + 4, what.size - 40); OF = code; }
        return moved(what.at.key, argv[2], argv[3], argv[4]);
    }
    if (str_eq(cmd, "keygen")) {
        if (argc > 3 && !strkey_decode(at, STRKEY_CONTRACT, argv[3])) die("WALLET is the address of one, C and 55 more characters");
        new_key(&k, argv[2], argc > 3 ? argv[3] : null);
    } else load_key(&k, argv[2]);
    wipe(k.seed, sizeof k.seed);
    const char *payer = argv[2], *whose = argv[COMMANDS[i].owner && argc > words ? words : 2];
    wallet_of(&m, net, whose, told(at, whose) ? at : null);
    const holder me = account_of(k.pub);
    const bool address = str_eq(cmd, "address");
    if (address && argc > words && !token_of(&what, net, &m, argv[3])) die(NO_TOKEN);
    if (address || str_eq(cmd, "keygen")) {
        print("account "); print_key(STRKEY_ACCOUNT, me.key); print("\nkey     "); print_key(STRKEY_HASH, m.id);
        if (address && argc > words) { print("\ntoken   "); print_key(STRKEY_CONTRACT, what.at.key); }
    }
    else if (str_eq(cmd, "wallet")) {
        if (!m.first) die("this key is for a wallet that exists already");
        deliver(null, payer, null, tx_make, &m);
    }
    else if (str_eq(cmd, "maker") && argc == words) {
        if (!equal(me.key, MADE_THE_MAKER.key, 32)) die("only the account whose address is in this program can do that");
        deliver("the wallet's code", payer, null, tx_code, &(code){PQ, sizeof PQ});
        deliver("the maker's code", payer, null, tx_code, &(code){MAKER, sizeof MAKER}); deliver("the maker", payer, null, tx_maker, &m);
    } else if (str_eq(cmd, "renew") || str_eq(cmd, "maker")) {
        static renewal keep;
        if (!parse_u64(&n, argv[3]) || !n || n > 180) die("DAYS is 1 to 180, which is as long as the network allows");
        keep.m = &m; keep.maker = str_eq(cmd, "maker"); token_xlm(&keep.xlm, net);
        deliver("bringing it back", payer, null, tx_keep, &keep); keep.days = (u32)n; deliver("extending it", payer, null, tx_keep, &keep);
    } else {
        const bool send = str_eq(cmd, "send"), pay = send || str_eq(cmd, "pay"), keys = str_eq(cmd, "allow"), mint = str_eq(cmd, "mint"), swap = str_eq(cmd, "swap"), create = str_eq(cmd, "token");
        holder to = m.at; u64 number; bool numbered = false;
        u8 others[MANY - 1][32];
        if (mint || create) token_own(&what, net, &m); else if (!send) token_xlm(&what, net); else if (!token_of(&what, net, &m, argv[3])) die(NO_TOKEN);
        if (pay) {
            const char *s = argv[words - 2]; u8 b[40] = {0};
            numbered = s[0] == 'M' || s[0] == 'W'; to.is_contract = s[0] == 'C' || s[0] == 'W';
            const u8 kind = numbered ? to.is_contract ? STRKEY_MUXED_CONTRACT : STRKEY_MUXED_ACCOUNT : to.is_contract ? STRKEY_CONTRACT : STRKEY_ACCOUNT;
            if (!strkey_read(b, numbered ? 40 : 32, kind, s)) die("that address is not valid");
            copy(to.key, b, 32); number = load64be(b + 32);
        }
        if (swap) {
            static token usdc; u64 least;
            if (!token_of(&usdc, net, &m, USDC) || !parse_u64(&n, argv[3]) || !parse_u64(&least, argv[4]) || n >> 63 || least >> 63 || !swap_of(&x, &what, &usdc, &m, (i64)n, (i64)least)) die("STROOPS and LEAST are whole numbers above 0");
        }
        else if (create) x = (request){.m = &m, .what = what};
        else if (keys) {
            for (int a = 3; a < argc; a++) if (!strkey_decode(others[a - 3], STRKEY_HASH, argv[a])) die("KEY is what `pq address` says about another key file, X and 55 more characters");
            if (!keys_of(&x, &m, others, (u32)argc - 3)) die("name every key once, and not the one in KEYFILE, which stays");
        } else if (!parse_u64(&n, argv[words - 1]) || n >> 63 || !(mint ? mint_of(&x, &what, &m, (i64)n) : payment_of(&x, &what, &m, pay ? &m.at : &me, &to, numbered ? &number : null, (i64)n)))
            die("the amount is a whole number above 0, and the wallet cannot pay itself");
        const bool asked = pay || keys || mint || swap;
        if (after) once_more(&x.by, after);
        if (!deliver(null, payer, asked ? &x.by : null, create ? tx_token : asked ? tx_ask : tx_fund, &x)) { print("nothing new was sent"); print(unproven ? "\n" : again ? ". To do it once more on purpose, add: after, and that ledger\n" : ". To do it once more on purpose, wait about a minute\n"); return unproven ? UNSURE : 1; }
        if (mint || create) { print("token   "); print_key(STRKEY_CONTRACT, what.at.key); print("\n"); }
    }
    if (address || str_eq(cmd, "keygen")) print("\n");
    if (address || str_eq(cmd, "keygen") || str_eq(cmd, "wallet")) { print("wallet  "); print_key(STRKEY_CONTRACT, m.at.key); print("\n"); }
    return unproven ? UNSURE : 0;
}
#endif
