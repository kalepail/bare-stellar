// Calling contracts written in Cable. The compiler's plan for a function says what it touches, so the
// footprint, the authorization and the size of every write are worked out here, before anything is sent. This is what
// other Stellar tools ask an RPC server to simulate.

typedef struct { u8 b[1024]; writer w; u32 at[MAX_PARAM + 1]; u32 n; } call_args; // encoded SCVals; argument i is b[at[i]..at[i+1]]

static u32 most_bytes(type t) { return t == T_ADDRESS ? 44 : t == T_AMOUNT || t == T_SYMBOL ? 20 : t == T_VOID ? 4 : 8; } // of an SCVal

static const char *encode_args(call_args *a, const fn_plan *f, int argc, char **argv) {
    a->w = (writer){.p = a->b, .cap = sizeof a->b};
    a->n = 0;
    if (argc != f->params) return argc < f->params ? "too few arguments for that function" : "too many arguments for that function";
    for (int i = 0; i < argc; i++) {
        const char *s = argv[i];
        writer *w = &a->w;
        u64 v;
        u8 key[32];
        a->at[a->n++] = (u32)w->len;
        switch (f->param[i]) {
            case T_BOOL:
                if (!str_eq(s, "true") && !str_eq(s, "false")) return "a bool argument is true or false";
                w_u32(w, SCV_BOOL); w_u32(w, s[0] == 't');
                break;
            case T_U32:
                if (!parse_u64(&v, s) || v >> 32) return "a u32 argument is a number below 4294967296";
                w_u32(w, SCV_U32); w_u32(w, (u32)v);
                break;
            case T_AMOUNT:
                if (!parse_u64(&v, s) || v >> 55) return "an amount argument is a number below 36028797018963968";
                w_u32(w, SCV_I128); w_u64(w, 0); w_u64(w, v);
                break;
            case T_ADDRESS:
                w_u32(w, SCV_ADDRESS);
                if (strkey_decode(key, STRKEY_ACCOUNT, s)) { w_u32(w, 0); w_u32(w, 0); }
                else if (strkey_decode(key, STRKEY_CONTRACT, s)) w_u32(w, 1);
                else return "an address argument starts with G or C";
                w_raw(w, key, 32);
                break;
            case T_SYMBOL:
                if (str_len(s) == 0 || str_len(s) > 9) return "a symbol argument is 1 to 9 characters";
                for (const char *c = s; *c; c++) if (!letter(*c) && !digit(*c)) return "a symbol argument is letters, digits and _";
                w_u32(w, SCV_SYMBOL); w_var(w, s, str_len(s));
                break;
            case T_VOID: break;
        }
    }
    a->at[a->n] = (u32)a->w.len;
    return null;
}

// Fills the footprint for one call and returns the most bytes it can write.
static u32 plan_footprint(footprint *f, const program *p, const fn_plan *fn, const u8 id[32], const u8 wasm_hash[32], const call_args *a) {
    u32 bytes = 0;
    footprint_begin(f);
    w_code_key(footprint_add(f, false), wasm_hash);
    w_instance_key(footprint_add(f, fn->writes_instance), id);
    if (fn->writes_instance) { // single values live together inside the contract's instance entry
        bytes += 104 + 4;
        for (int i = 0; i < p->states; i++) if (p->state[i].key == T_VOID) bytes += 8 + most_bytes(p->state[i].value);
    }
    for (int i = 0; i < fn->touches; i++) {
        const touch *t = &fn->touched[i];
        const u8 *arg = a->b + a->at[t->param];
        u32 size = a->at[t->param + 1] - a->at[t->param];
        bool write = t->write, repeated = false;
        for (int j = 0; j < fn->touches; j++) { // two parameters can name the same entry, and a key may be listed only once
            const touch *o = &fn->touched[j];
            if (j == i || o->state != t->state || a->at[o->param + 1] - a->at[o->param] != size || !equal(a->b + a->at[o->param], arg, size)) continue;
            write |= o->write;
            repeated |= j < i;
        }
        if (repeated) continue;
        writer *w = footprint_add(f, write);
        w_u32(w, KEY_CONTRACT_DATA); w_contract(w, id);
        bool numbered = p->state[t->state].numbered; // see build_keys in lang.c
        if (numbered) { w_u32(w, SCV_VEC); w_u32(w, 1); w_u32(w, 2); w_u32(w, SCV_U32); w_u32(w, t->state); }
        w_raw(w, arg, size);
        w_u32(w, PERSISTENT);
        if (write) bytes += 56 + (numbered ? 20 : 0) + size + most_bytes(p->state[t->state].value);
    }
    return bytes;
}

static const fn_plan *find_fn(const program *p, const char *name) { for (int i = 0; i < p->fns; i++) if (str_eq(p->fn[i].id.s, name)) return &p->fn[i]; return null; }

static const char *contract_call(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const program *prog,
                                 const u8 id[32], const char *function, int argc, char **argv) {
    static footprint f;
    static call_args a;
    u8 wasm_hash[32];
    const fn_plan *fn = find_fn(prog, function);
    if (!fn || str_eq(function, "__constructor")) return "the contract has no function with that name";
    const char *problem = encode_args(&a, fn, argc, argv);
    if (problem) return problem;
    for (int i = 0; i < fn->auths; i++) { // an account's encoding: address, account, Ed25519, key
        const u8 *arg = a.b + a.at[fn->auth[i]];
        if (load32be(arg + 4) != 0 || !equal(arg + 12, p->source, 32)) return "this call needs the authorization of someone other than the sender, which is not supported yet";
        if (i) return "this call asks the sender for authorization twice, which the host refuses";
    }
    sha256(wasm_hash, prog->wasm, prog->size);
    u32 bytes = plan_footprint(&f, prog, fn, id, wasm_hash, &a);
    invocation call = {id, function, a.n, &a.w};
    return tx_invoke(t, network, p, k, &call, 1, fn->auths > 0, &f, (tx_resources){.instructions = most_work(prog, fn), .write_bytes = bytes, .fee = 5000000}) ? null : "could not build it";
}

// upload_seq is the sequence number of the upload before it. The address comes from that and the arguments, so it is new
// for every launch, and still the same when a launch that was cut short is repeated.
static const char *contract_create(transaction *t, const u8 network[32], const tx_params *p, const keypair *k, const program *prog,
                                   i64 upload_seq, u8 id[32], int argc, char **argv) {
    static footprint f;
    static call_args a;
    static const fn_plan nothing;
    u8 wasm_hash[32], salt[32], number[8];
    sha256_ctx s;
    const fn_plan *fn = find_fn(prog, "__constructor");
    const char *problem = encode_args(&a, fn ? fn : &nothing, argc, argv);
    if (problem) return problem;
    sha256(wasm_hash, prog->wasm, prog->size);
    store64be(number, (u64)upload_seq);
    sha256_init(&s); sha256_update(&s, number, 8); sha256_update(&s, a.w.p, a.w.len); sha256_final(&s, salt);
    holder me = account_of(p->source);
    contract_id(id, network, &me, salt);
    fn_plan creating = fn ? *fn : nothing;
    creating.writes_instance = true;
    u32 bytes = plan_footprint(&f, prog, &creating, id, wasm_hash, &a);
    return tx_create_contract(t, network, p, k, wasm_hash, salt, a.n, &a.w, &f, (tx_resources){.instructions = 1000000 + most_work(prog, &creating), .write_bytes = bytes, .fee = 5000000}) ? null : "could not build it";
}

// A successful call's result on the ledger is only SHA-256(return value || events). For a call without events, small
// return values can be recovered by trying them.
static bool guess_return(const u8 want[32]) {
    u8 h[32], b[24];
    static const struct { u32 kind, size; const char *name; } K[] = {{SCV_U32, 8, "u32 "}, {SCV_I128, 20, "amount "}};
    zero(b, sizeof b);
    for (u32 v = 0; v < 2; v++) { store32be(b, SCV_BOOL); store32be(b + 4, v); sha256(h, b, 12); if (equal(h, want, 32)) { print(v ? "true" : "false"); return true; } }
    store32be(b, SCV_VOID); store32be(b + 4, 0); sha256(h, b, 8);
    if (equal(h, want, 32)) { print("nothing"); return true; }
    for (int i = 0; i < 2; i++) for (u32 v = 0; v < 2000000; v++) {
        zero(b, sizeof b); store32be(b, K[i].kind); store32be(b + K[i].size - 4, v);
        sha256(h, b, K[i].size + 4);
        if (equal(h, want, 32)) { print(K[i].name); print_u64(v); return true; }
    }
    return false;
}
