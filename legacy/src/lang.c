// Cable: one pass from source text to Soroban wasm. See lang/README.md.
//
// There is no simulation in this project, so the compiler has to know what a call will touch. The language is
// restricted until that is decidable: state is declared, and a map may only be indexed by a function's own parameter.
// From that, compile() derives for every function which ledger entries it reads and writes, how large they can get,
// and whose authorization it needs. That is the "plan".

typedef enum { T_VOID, T_BOOL, T_U32, T_AMOUNT, T_ADDRESS, T_SYMBOL } type;
static const char *const TYPE_NAME[] = {"nothing", "bool", "u32", "amount", "address", "symbol"};

enum { MAX_STATE = 32, MAX_FN = 32, MAX_PARAM = 10, MAX_TOUCH = 16, MAX_LOCAL = 64, NAME_MAX = 32, MODULE_MAX = 65536 };
typedef struct { char s[NAME_MAX + 1]; } name;
typedef struct { name id; type key, value; bool numbered; } state_def;     // key T_VOID: a single value in the instance entry
typedef struct { u8 state, param; bool write; u32 key; } touch;            // one map entry, chosen by one parameter; its key is in wasm local `key`
typedef struct {
    name id;
    type param[MAX_PARAM], result;
    int params, touches, auths;
    touch touched[MAX_TOUCH];
    u8 auth[MAX_PARAM];                                                    // which parameters must authorize the call
    bool writes_instance, loops;
} fn_plan;
typedef struct {
    u8 wasm[MODULE_MAX]; usize size;
    state_def state[MAX_STATE]; int states;
    fn_plan fn[MAX_FN]; int fns;
    const char *error; u32 line;                                           // set when compilation failed
} program;

// ---- output ------------------------------------------------------------------------------------

typedef struct { u8 b[MODULE_MAX]; usize n; bool full; } bytes;
static void b1(bytes *o, u8 v) { if (o->n < sizeof o->b) o->b[o->n++] = v; else o->full = true; }
static void bn(bytes *o, const void *p, usize n) { const u8 *q = p; if (n > sizeof o->b - o->n) o->full = true; else while (n--) b1(o, *q++); }
static void leb(bytes *o, u64 v) { do { u8 c = v & 127; v >>= 7; b1(o, v ? c | 128 : c); } while (v); }
static void sleb(bytes *o, i64 v) { for (;;) { u8 c = v & 127; v >>= 7; if ((v == 0 && !(c & 64)) || (v == -1 && (c & 64))) { b1(o, c); return; } b1(o, c | 128); } }
static void section(bytes *o, u8 id, const bytes *body) { b1(o, id); leb(o, body->n); bn(o, body->b, body->n); }

// Wasm opcodes used.
enum { UNREACHABLE = 0x00, IF = 0x04, ELSE = 0x05, LOOP = 0x03, BLOCK = 0x02, END = 0x0b, BR = 0x0c, BR_IF = 0x0d, RETURN = 0x0f, CALL = 0x10, DROP = 0x1a,
       GET = 0x20, SET = 0x21, TEE = 0x22, I32_CONST = 0x41, I64_CONST = 0x42, I32_EQZ = 0x45, I32_NE = 0x47, I64_EQZ = 0x50, I64_EQ = 0x51, I64_NE = 0x52,
       I64_LT_S = 0x53, I64_LT_U = 0x54, I64_GT_U = 0x56, I64_LE_U = 0x58, I64_GE_U = 0x5a, I32_AND = 0x71, I64_ADD = 0x7c, I64_SUB = 0x7d, I64_MUL = 0x7e,
       I64_DIV_U = 0x80, I64_REM_U = 0x82, I64_OR = 0x84, I64_SHL = 0x86, I64_SHR_U = 0x88, I32_WRAP = 0xa7, I64_EXTEND_U = 0xad, NO_RESULT = 0x40, I32 = 0x7f, I64 = 0x7e };

// Host functions used: module, name, number of arguments. All take and return i64.
typedef enum { H_PUT, H_HAS, H_LOAD, H_AUTH, H_VEC, H_PUSH, H_EVENT, H_COMPARE, H_LEDGER, H_COUNT } host_fn;
static const struct { char module, name; u8 args; } HOST[H_COUNT] = {
    {'l', '_', 3}, {'l', '0', 2}, {'l', '1', 2}, {'a', '0', 1}, {'v', '_', 0}, {'v', '6', 2}, {'x', '1', 2}, {'x', '0', 2}, {'x', '3', 0}};

enum { TAG_VOID = 2, TAG_ERROR = 3, TAG_U32 = 4, TAG_I128 = 11, TAG_SYMBOL = 14, TAG_VEC = 75, TAG_ADDRESS = 77 };
enum { STORE_PERSISTENT = 1, STORE_INSTANCE = 2 };

// ---- compiler state ----------------------------------------------------------------------------

typedef enum { K_EOF, K_WORD, K_NUMBER, K_SYMBOL, K_PUNCT } token_kind;
typedef struct { name id; type t; u32 index; bool param; } local;
typedef struct {
    const char *p, *end;
    u32 line;
    token_kind kind;
    name word;                    // for K_WORD and K_SYMBOL
    u64 number;
    char punct[3];
    program *out;
    int import_index[H_COUNT], imports;
    bytes code, body;
    local locals[MAX_LOCAL]; int nlocals;
    u8 wasm_locals[1024]; u32 nwasm, nparams; // value type of every wasm local, parameters excluded
    fn_plan *fn;
    bool in_init;
    int depth;                    // of nested expressions and blocks: this parser is recursive and the stack is not endless
    usize last_return;            // position just after the last RETURN emitted, to drop a redundant one
} compiler;
static compiler Z;

static void bad(const char *why) { if (!Z.out->error) { Z.out->error = why; Z.out->line = Z.line; } Z.kind = K_EOF; Z.p = Z.end; }
static bool failed(void) { return Z.out->error != null; }

static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static bool digit(char c) { return c >= '0' && c <= '9'; }

static void next(void) {
    if (failed()) { Z.kind = K_EOF; return; }
    for (;;) {
        while (Z.p < Z.end && (*Z.p == ' ' || *Z.p == '\t' || *Z.p == '\r' || *Z.p == '\n')) Z.line += *Z.p++ == '\n';
        if (Z.p + 1 < Z.end && Z.p[0] == '/' && Z.p[1] == '/') while (Z.p < Z.end && *Z.p != '\n') Z.p++;
        else break;
    }
    if (Z.p == Z.end) { Z.kind = K_EOF; return; }
    char c = *Z.p;
    if (letter(c) || c == '\'') {
        int n = 0;
        Z.kind = c == '\'' ? K_SYMBOL : K_WORD;
        if (c == '\'') Z.p++;
        while (Z.p < Z.end && (letter(*Z.p) || digit(*Z.p))) { if (n == NAME_MAX) { bad("names can be at most 32 characters"); return; } Z.word.s[n++] = *Z.p++; }
        Z.word.s[n] = 0;
        if (c == '\'') {
            if (Z.p == Z.end || *Z.p != '\'') { bad("symbols are written 'like_this'"); return; }
            Z.p++;
            if (n == 0 || n > 9) bad("symbols are 1 to 9 characters: the size that fits in one machine word");
        }
        return;
    }
    if (digit(c)) {
        Z.kind = K_NUMBER;
        Z.number = 0;
        for (; Z.p < Z.end && (digit(*Z.p) || *Z.p == '_'); Z.p++) {
            if (*Z.p == '_') continue;
            Z.number = Z.number * 10 + (u64)(*Z.p - '0');
            if (Z.number >> 55) { bad("number too large"); return; }
        }
        if (Z.p < Z.end && letter(*Z.p)) bad("malformed number");
        return;
    }
    Z.kind = K_PUNCT;
    Z.punct[0] = *Z.p++;
    Z.punct[1] = Z.punct[2] = 0;
    if (Z.p < Z.end) {
        char d = *Z.p;
        if ((d == '=' && (c == '=' || c == '!' || c == '<' || c == '>')) || (c == '-' && d == '>')) { Z.punct[1] = d; Z.p++; }
    }
}
static bool at(const char *s) { return (Z.kind == K_PUNCT && str_eq(Z.punct, s)) || (Z.kind == K_WORD && str_eq(Z.word.s, s)); }
static bool take(const char *s) { if (!at(s)) return false; next(); return true; }
static void need(const char *s, const char *why) { if (!take(s)) bad(why); }
static name need_name(const char *why) {
    static const char *const reserved[] = {"state", "fn", "init", "let", "if", "else", "while", "return", "fail", "auth", "emit", "has", "and", "or", "not", "true", "false", "ledger", "bool", "u32", "amount", "address", "symbol"};
    name n = Z.word;
    if (Z.kind != K_WORD) { bad(why); return n; }
    for (usize i = 0; i < countof(reserved); i++) if (str_eq(n.s, reserved[i])) { bad("that word is part of the language"); return n; }
    next();
    return n;
}
static type need_type(void) {
    for (type t = T_BOOL; t <= T_SYMBOL; t++) if (take(TYPE_NAME[t])) return t;
    bad("expected a type: bool, u32, amount, address or symbol");
    return T_U32;
}

// ---- emitting ----------------------------------------------------------------------------------

static void op(u8 o) { b1(&Z.body, o); }
static void op_u(u8 o, u64 v) { b1(&Z.body, o); leb(&Z.body, v); }
static void constant(i64 v) { op(I64_CONST); sleb(&Z.body, v); }
static void small(i32 v) { op(I32_CONST); sleb(&Z.body, v); }
static void host(host_fn h) {
    if (Z.import_index[h] < 0) Z.import_index[h] = Z.imports++; // every import costs every call, so only what is used
    op_u(CALL, (u64)Z.import_index[h]);
}
static u32 new_wasm_local(u8 valtype) {
    if (Z.nwasm == sizeof Z.wasm_locals) { bad("too many values in one function"); return 0; }
    Z.wasm_locals[Z.nwasm] = valtype;
    return Z.nparams + Z.nwasm++;
}
static void trap_if(void) { op(IF); op(NO_RESULT); op(UNREACHABLE); op(END); }

static i64 symbol_word(const char *s) {
    u64 v = 0;
    for (; *s; s++) v = v << 6 | (u64)(*s == '_' ? 1 : digit(*s) ? *s - '0' + 2 : *s <= 'Z' ? *s - 'A' + 12 : *s - 'a' + 38);
    return (i64)(v << 8 | TAG_SYMBOL);
}
// Working form: numbers are plain i64, bools are i32, addresses and symbols stay as the host's tagged words.
static void box(type t) {
    if (t == T_U32) { constant(32); op(I64_SHL); constant(TAG_U32); op(I64_OR); }
    else if (t == T_AMOUNT) { constant(8); op(I64_SHL); constant(TAG_I128); op(I64_OR); }
    else if (t == T_BOOL) op(I64_EXTEND_U);
    else if (t == T_VOID) constant(TAG_VOID);
}
static void unbox(type t) {
    if (t == T_U32) { constant(32); op(I64_SHR_U); }
    else if (t == T_AMOUNT) { constant(8); op(I64_SHR_U); }
    else if (t == T_BOOL) op(I32_WRAP);
}
// The host only promises that an argument is some valid word. Everything about its type is checked here.
static void check_argument(u32 i, type t) {
    op_u(GET, i);
    if (t == T_BOOL) { constant(1); op(I64_GT_U); }
    else {
        op(I32_WRAP);
        if (t == T_AMOUNT || t == T_SYMBOL) { small(255); op(I32_AND); }
        small(t == T_U32 ? TAG_U32 : t == T_AMOUNT ? TAG_I128 : t == T_SYMBOL ? TAG_SYMBOL : TAG_ADDRESS);
        op(I32_NE);
    }
    trap_if();
    if (t == T_AMOUNT) { op_u(GET, i); constant(0); op(I64_LT_S); trap_if(); } // amounts are never negative
}
static void check_range(type t) { // traps if the number on the stack left its type, underflow included
    u32 tmp = new_wasm_local(I64);
    op_u(TEE, tmp);
    constant(t == T_U32 ? 32 : 55);
    op(I64_SHR_U); op(I64_EQZ); op(I32_EQZ);
    trap_if();
    op_u(GET, tmp);
}

// ---- expressions -------------------------------------------------------------------------------

static local *find_local(const char *s) { for (int i = Z.nlocals - 1; i >= 0; i--) if (str_eq(Z.locals[i].id.s, s)) return &Z.locals[i]; return null; }
static int find_state(const char *s) { for (int i = 0; i < Z.out->states; i++) if (str_eq(Z.out->state[i].id.s, s)) return i; return -1; }

static type expression(void);

static void want(type got, type wanted) {
    if (got == wanted || failed()) return;
    static char msg[80];
    usize n = 0;
    const char *parts[] = {"expected ", TYPE_NAME[wanted], " but this is ", TYPE_NAME[got]};
    for (int i = 0; i < 4; i++) for (const char *c = parts[i]; *c; c++) msg[n++] = *c;
    msg[n] = 0;
    bad(msg);
}

// Parses an optional [param] after a state name and leaves the key in a wasm local. Records the access in the plan.
typedef struct { int state; u32 key; } place;
static place state_place(int s, bool write) {
    state_def *d = &Z.out->state[s];
    place at_ = {s, 0};
    if (d->key == T_VOID) { Z.fn->writes_instance |= write; return at_; }
    need("[", "this state is a map: say which entry, like balance[who]");
    local *l = Z.kind == K_WORD ? find_local(Z.word.s) : null;
    if (!l || !l->param) { bad("a map can only be indexed by one of the function's own parameters, so that callers know in advance what the call touches"); return at_; }
    want(l->t, d->key);
    next();
    need("]", "expected ]");
    int i = 0;
    while (i < Z.fn->touches && !(Z.fn->touched[i].state == s && Z.fn->touched[i].param == l->index)) i++;
    if (i == MAX_TOUCH) { bad("a function can touch at most 16 map entries"); return at_; }
    bool as_is = !d->numbered && (l->t == T_ADDRESS || l->t == T_SYMBOL);    // the parameter already is the key
    if (i == Z.fn->touches) Z.fn->touched[Z.fn->touches++] = (touch){(u8)s, (u8)l->index, false, as_is ? l->index : new_wasm_local(I64)};
    Z.fn->touched[i].write |= write;
    at_.key = Z.fn->touched[i].key;
    return at_;
}
// Parameters never change, so neither do the keys made from them: each is built once, before the body runs.
// The first map with a given index type uses the index itself as the key. Later ones add their state number, which
// keeps them apart: a plain index and a [number, index] pair are never equal, and neither are indexes of two types.
static void build_keys(void) {
    for (int i = 0; i < Z.fn->touches; i++) {
        const touch *t = &Z.fn->touched[i];
        const state_def *d = &Z.out->state[t->state];
        if (t->key == t->param) continue;
        if (d->numbered) { host(H_VEC); constant((i64)t->state << 32 | TAG_U32); host(H_PUSH); }
        op_u(GET, t->param); if (d->key != T_ADDRESS && d->key != T_SYMBOL) box(d->key);
        if (d->numbered) host(H_PUSH);
        op_u(SET, t->key);
    }
}
static void push_key(place p) {
    if (Z.out->state[p.state].key == T_VOID) constant((i64)p.state << 32 | TAG_U32);
    else op_u(GET, p.key);
}
static i64 storage(place p) { return Z.out->state[p.state].key == T_VOID ? STORE_INSTANCE : STORE_PERSISTENT; }
static void state_has(place p) { push_key(p); constant(storage(p)); host(H_HAS); op(I32_WRAP); }
static type state_read(place p) { // numbers and bools that were never written read as zero; anything else must exist
    type t = Z.out->state[p.state].value;
    bool defaulted = t == T_U32 || t == T_AMOUNT || t == T_BOOL;
    if (defaulted) { state_has(p); op(IF); op(t == T_BOOL ? I32 : I64); }
    push_key(p); constant(storage(p)); host(H_LOAD); unbox(t);
    if (defaulted) { op(ELSE); if (t == T_BOOL) small(0); else constant(0); op(END); }
    return t;
}

static type primary(void) {
    type t = T_U32;
    if (take("(")) { t = expression(); need(")", "expected )"); return t; }
    if (Z.kind == K_NUMBER) { constant((i64)Z.number); t = Z.number >> 32 ? T_AMOUNT : T_U32; next(); return t; }
    if (Z.kind == K_SYMBOL) { constant(symbol_word(Z.word.s)); next(); return T_SYMBOL; }
    if (take("true")) { small(1); return T_BOOL; }
    if (take("false")) { small(0); return T_BOOL; }
    if (take("ledger")) { host(H_LEDGER); unbox(T_U32); return T_U32; }
    if (take("amount")) { need("(", "expected amount(...)"); want(expression(), T_U32); need(")", "expected )"); return T_AMOUNT; }
    if (take("has")) {
        int s = Z.kind == K_WORD ? find_state(Z.word.s) : -1;
        if (s < 0) { bad("has takes the name of some state"); return T_BOOL; }
        next();
        state_has(state_place(s, false));
        return T_BOOL;
    }
    if (Z.kind == K_WORD) {
        local *l = find_local(Z.word.s);
        int s = find_state(Z.word.s);
        if (l) { op_u(GET, l->index); t = l->t; next(); return t; }
        if (s >= 0) { next(); return state_read(state_place(s, false)); }
        bad("there is nothing with that name here");
        return t;
    }
    bad("expected a value");
    return t;
}
// A bare number literal is a u32 unless the other side is an amount.
static bool lone_literal(usize start) { // is the code since start exactly one constant?
    usize i = start + 1;
    if (Z.body.n <= start || Z.body.b[start] != I64_CONST) return false;
    while (i < Z.body.n && Z.body.b[i] & 128) i++;
    return i + 1 == Z.body.n;
}
static type operand(type (*parse)(void), bool *literal) { usize start = Z.body.n; type t = parse(); *literal = t == T_U32 && lone_literal(start); return t; }
static type agree(type a, bool a_literal, type b, bool b_literal) {
    if (a == T_U32 && a_literal && b == T_AMOUNT) return b;
    if (b == T_U32 && b_literal && a == T_AMOUNT) return a;
    want(b, a);
    return a;
}
static void number_only(type t) { if (t != T_U32 && t != T_AMOUNT) bad("arithmetic needs numbers"); }

static type product(void) {
    bool la, lb;
    type t = operand(primary, &la);
    while (at("*") || at("/") || at("%")) {
        char o = Z.punct[0];
        next();
        number_only(t);
        type u = operand(primary, &lb);                           // on its own line: lb is not set until this returns
        if (o != '*') { t = agree(t, la, u, lb); op(o == '/' ? I64_DIV_U : I64_REM_U); } // dividing by zero traps by itself
        else {
            t = agree(t, la, u, lb);
            if (t == T_U32) op(I64_MUL);                          // cannot exceed 64 bits
            else {                                                // a*b, trapping unless (a*b)/b == a
                u32 a = new_wasm_local(I64), b = new_wasm_local(I64), p = new_wasm_local(I64);
                op_u(SET, b); op_u(SET, a);
                op_u(GET, a); op_u(GET, b); op(I64_MUL); op_u(SET, p);
                op_u(GET, b); op(I64_EQZ); op(I32_EQZ); op(IF); op(NO_RESULT);
                op_u(GET, p); op_u(GET, b); op(I64_DIV_U); op_u(GET, a); op(I64_NE); trap_if();
                op(END);
                op_u(GET, p);
            }
            check_range(t);
        }
        la = false;
    }
    return t;
}
static type sum(void) {
    bool la, lb;
    type t = operand(product, &la);
    while (at("+") || at("-")) {
        u8 o = Z.punct[0] == '+' ? I64_ADD : I64_SUB;
        next();
        number_only(t);
        type u = operand(product, &lb);
        t = agree(t, la, u, lb);
        op(o);
        check_range(t);
        la = false;
    }
    return t;
}
static type comparison(void) {
    bool la, lb;
    type t = operand(sum, &la);
    static const struct { const char *s; u8 o; } C[] = {{"==", I64_EQ}, {"!=", I64_NE}, {"<", I64_LT_U}, {">", I64_GT_U}, {"<=", I64_LE_U}, {">=", I64_GE_U}};
    for (usize i = 0; i < countof(C); i++) if (at(C[i].s)) {
        next();
        if (t == T_BOOL) { bad("use and, or, not with bools"); return t; }
        type u = operand(sum, &lb);
        t = agree(t, la, u, lb);
        if (i >= 2) number_only(t);
        if (t == T_ADDRESS) { host(H_COMPARE); op(I64_EQZ); if (i == 1) op(I32_EQZ); } // an address is a handle; only the host can compare what it names
        else op(C[i].o);
        return T_BOOL;
    }
    return t;
}
static type negation(void) {
    bool flip = false;
    if (at("not")) { while (take("not")) flip = !flip; want(comparison(), T_BOOL); if (flip) op(I32_EQZ); return T_BOOL; }
    return comparison();
}
static type expression(void) { // and/or stop early, so `has x and x > 3` is safe
    if (++Z.depth > 200) bad("nested too deeply");
    type t = negation();
    bool ands = at("and");
    while (at("and") || at("or")) {
        bool is_and = at("and");
        if (is_and != ands) { bad("`and` and `or` together need parentheses, to say which goes first"); break; }
        next();
        want(t, T_BOOL);
        op(IF); op(I32);
        if (!is_and) { small(1); op(ELSE); }
        want(negation(), T_BOOL);
        if (is_and) { op(ELSE); small(0); }
        op(END);
    }
    Z.depth--;
    return t;
}
// An expression whose type is already known, so a literal can become an amount.
static void expression_of(type t) {
    bool literal;
    type got = operand(expression, &literal);
    if (!(literal && t == T_AMOUNT)) want(got, t);
}

// ---- statements --------------------------------------------------------------------------------

static bool block(void);

static bool statement(void) { // true if control cannot continue past it
    if (take("let")) {
        name n = need_name("expected a name after let");
        if (find_local(n.s) || find_state(n.s) >= 0) bad("that name is already taken");
        need("=", "expected = after the name");
        type t = expression();
        if (Z.nlocals == MAX_LOCAL) { bad("too many names in one function"); return false; }
        u32 i = new_wasm_local(t == T_BOOL ? I32 : I64);
        op_u(SET, i);
        Z.locals[Z.nlocals++] = (local){n, t, i, false};
        return false;
    }
    if (take("if")) {
        want(expression(), T_BOOL);
        op(IF); op(NO_RESULT);
        bool a = block(), b = false;
        if (take("else")) { op(ELSE); if (++Z.depth > 200) bad("nested too deeply"); b = at("if") ? statement() : block(); Z.depth--; }
        op(END);
        return a && b;
    }
    if (take("while")) {
        Z.fn->loops = true;                                    // so how long it runs is no longer known in advance
        op(BLOCK); op(NO_RESULT); op(LOOP); op(NO_RESULT);
        want(expression(), T_BOOL);
        op(I32_EQZ); op_u(BR_IF, 1);
        block();
        op_u(BR, 0); op(END); op(END);
        return false;
    }
    if (take("return")) {
        if (Z.fn->result != T_VOID) { expression_of(Z.fn->result); }
        box(Z.fn->result);
        op(RETURN);
        Z.last_return = Z.body.n;
        return true;
    }
    if (take("fail")) { // an error returned to the caller undoes everything the call did
        if (Z.kind != K_NUMBER || Z.number >> 32) { bad("fail takes an error number"); return true; }
        constant((i64)(Z.number << 32 | TAG_ERROR));
        next();
        op(RETURN);
        Z.last_return = Z.body.n;
        return true;
    }
    if (take("auth")) {
        local *l = Z.kind == K_WORD ? find_local(Z.word.s) : null;
        if (Z.in_init) bad("init runs while the contract is being created and cannot ask for authorization");
        if (!l || !l->param || l->t != T_ADDRESS) { bad("auth takes one of the function's own address parameters"); return false; }
        for (int i = 0; i < Z.fn->auths; i++) if (Z.fn->auth[i] == l->index) { bad("the host allows only one auth per address per call"); return false; }
        Z.fn->auth[Z.fn->auths++] = (u8)l->index;
        op_u(GET, l->index); host(H_AUTH); op(DROP);
        next();
        return false;
    }
    if (take("emit")) { // emit 'transfer', from, to: n
        int topics = 0;
        host(H_VEC);
        do { if (++topics > 4) bad("an event can have at most 4 topics"); box(expression()); host(H_PUSH); } while (take(","));
        need(":", "expected : and the event's value");
        box(expression());
        host(H_EVENT); op(DROP);
        return false;
    }
    if (Z.kind == K_WORD) {
        local *l = find_local(Z.word.s);
        int s = find_state(Z.word.s);
        if (l) {
            if (l->param) { bad("parameters cannot be changed"); return false; }
            next(); need("=", "expected =");
            expression_of(l->t);
            op_u(SET, l->index);
            return false;
        }
        if (s >= 0) {
            next();
            place p = state_place(s, true);
            need("=", "expected =");
            push_key(p);
            expression_of(Z.out->state[s].value); box(Z.out->state[s].value);
            constant(storage(p)); host(H_PUT); op(DROP);
            return false;
        }
        bad("there is nothing with that name here");
        return false;
    }
    bad("expected a statement");
    return false;
}
static bool block(void) {
    if (++Z.depth > 200) bad("nested too deeply");
    int outer = Z.nlocals;
    bool ended = false;
    need("{", "expected {");
    while (!at("}") && Z.kind != K_EOF) {
        if (ended) bad("this can never run");
        ended = statement();
    }
    need("}", "expected }");
    Z.nlocals = outer;
    Z.depth--;
    return ended;
}

static void function(bool init) {
    program *out = Z.out;
    if (out->fns == MAX_FN) { bad("too many functions"); return; }
    fn_plan *f = Z.fn = &out->fn[out->fns];
    zero(f, sizeof *f);
    Z.in_init = init;
    Z.nlocals = 0; Z.nwasm = 0; Z.body.n = 0; Z.last_return = 0;
    if (init) copy(f->id.s, "__constructor", 14);
    else f->id = need_name("expected a function name");
    if (f->id.s[0] == '_' && f->id.s[1] == '_' && !init) bad("names starting with __ are reserved by the network");
    for (int i = 0; i < out->fns; i++) if (str_eq(out->fn[i].id.s, f->id.s)) bad("there is already a function with that name");
    need("(", "expected (");
    while (!at(")") && Z.kind != K_EOF) {
        if (f->params == MAX_PARAM) { bad("a function can take at most 10 parameters"); return; }
        name n = need_name("expected a parameter name");
        if (find_local(n.s) || find_state(n.s) >= 0) bad("that name is already taken");
        need(":", "expected : and a type");
        type t = need_type();
        Z.locals[Z.nlocals++] = (local){n, t, (u32)f->params, true};
        f->param[f->params++] = t;
        if (!at(")")) need(",", "expected , or )");
    }
    need(")", "expected )");
    f->result = T_VOID;
    if (take("->")) { if (init) bad("init returns nothing"); f->result = need_type(); }
    Z.nparams = (u32)f->params;
    out->fns++;
    for (int i = 0; i < f->params; i++) {
        type t = f->param[i];
        check_argument((u32)i, t);
        if (t == T_U32 || t == T_AMOUNT) { op_u(GET, (u32)i); unbox(t); op_u(SET, (u32)i); }
        else if (t == T_BOOL) { // parameters arrive as i64; a bool works as i32, so it moves to a local of its own
            u32 l = new_wasm_local(I32);
            op_u(GET, (u32)i); op(I32_WRAP); op_u(SET, l);
            Z.locals[i].index = l;
        }
    }
    static bytes checks, keys;                                // the keys go between the checks and the body, once it is known which are used
    checks = Z.body; Z.body.n = 0; Z.last_return = 0;
    bool ended = block();
    if (failed()) return;                                     // the body may be cut short, so do not touch it
    if (!ended && f->result != T_VOID) bad("not every path returns a value");
    if (!ended) box(T_VOID);
    else if (Z.last_return == Z.body.n) Z.body.n--;           // falling off the end returns anyway
    else op(UNREACHABLE);
    op(END);
    static bytes body;
    body = Z.body; Z.body.n = 0; build_keys(); keys = Z.body;

    bytes *c = &Z.code;
    static bytes locals;
    locals.n = 0;
    u32 groups = 0;
    for (u32 i = 0; i < Z.nwasm; i++) groups += i == 0 || Z.wasm_locals[i] != Z.wasm_locals[i - 1];
    leb(&locals, groups);
    for (u32 i = 0; i < Z.nwasm; ) {
        u32 n = 1;
        while (i + n < Z.nwasm && Z.wasm_locals[i + n] == Z.wasm_locals[i]) n++;
        leb(&locals, n); b1(&locals, Z.wasm_locals[i]);
        i += n;
    }
    leb(c, locals.n + checks.n + keys.n + body.n);
    bn(c, locals.b, locals.n);
    bn(c, checks.b, checks.n);
    bn(c, keys.b, keys.n);
    bn(c, body.b, body.n);
    if (checks.full || keys.full || body.full || c->full) bad("the program is too large");
}

static bool compile(program *out, const char *source, usize n) {
    zero(out, sizeof *out);
    zero(&Z, sizeof Z);
    Z.out = out; Z.p = source; Z.end = source + n; Z.line = 1;
    for (int i = 0; i < H_COUNT; i++) Z.import_index[i] = -1;
    next();
    while (Z.kind != K_EOF) {
        if (take("state")) {
            if (out->fns) bad("declare all state before the first function");
            if (out->states == MAX_STATE) bad("too many state declarations");
            if (failed()) break;
            state_def *d = &out->state[out->states];
            d->id = need_name("expected a name");
            if (find_state(d->id.s) >= 0) bad("there is already state with that name");
            d->key = T_VOID;
            if (take("[")) { d->key = need_type(); if (d->key == T_BOOL) bad("a map cannot be indexed by bool"); need("]", "expected ]"); }
            need(":", "expected : and a type");
            for (int i = 0; i < out->states; i++) d->numbered |= out->state[i].key == d->key;
            d->value = need_type();
            out->states++;
        } else if (take("init")) function(true);
        else if (take("fn")) function(false);
        else bad("expected state, init or fn");
    }
    if (!failed() && !out->fns) bad("a contract needs at least one function");
    if (failed()) return false;

    // Module: one function type per arity in use, since everything is i64.
    static bytes m, s;
    int type_of[MAX_PARAM + 1], types = 0;
    m.n = s.n = 0;
    for (int a = 0; a <= MAX_PARAM; a++) {
        bool used = false;
        for (int h = 0; h < H_COUNT; h++) used |= Z.import_index[h] >= 0 && HOST[h].args == a;
        for (int f = 0; f < out->fns; f++) used |= out->fn[f].params == a;
        type_of[a] = used ? types++ : -1;
    }
    bn(&m, "\0asm\1\0\0\0", 8);
    leb(&s, (u64)types);
    for (int a = 0; a <= MAX_PARAM; a++) if (type_of[a] >= 0) { b1(&s, 0x60); leb(&s, (u64)a); for (int i = 0; i < a; i++) b1(&s, I64); b1(&s, 1); b1(&s, I64); }
    section(&m, 1, &s); s.n = 0;
    if (Z.imports) {
        leb(&s, (u64)Z.imports);
        for (int i = 0; i < Z.imports; i++) for (int h = 0; h < H_COUNT; h++) if (Z.import_index[h] == i) {
            b1(&s, 1); b1(&s, (u8)HOST[h].module); b1(&s, 1); b1(&s, (u8)HOST[h].name); b1(&s, 0); leb(&s, (u64)type_of[HOST[h].args]);
        }
        section(&m, 2, &s); s.n = 0;
    }
    leb(&s, (u64)out->fns);
    for (int f = 0; f < out->fns; f++) leb(&s, (u64)type_of[out->fn[f].params]);
    section(&m, 3, &s); s.n = 0;
    leb(&s, (u64)out->fns);
    for (int f = 0; f < out->fns; f++) { usize k = str_len(out->fn[f].id.s); leb(&s, k); bn(&s, out->fn[f].id.s, k); b1(&s, 0); leb(&s, (u64)(Z.imports + f)); }
    section(&m, 7, &s); s.n = 0;
    leb(&s, (u64)out->fns);
    bn(&s, Z.code.b, Z.code.n);
    section(&m, 10, &s);
    static const u8 meta[32] = "\0\x1e\x11" "contractenvmetav0" "\0\0\0\0" "\0\0\0\x1e" "\0\0\0"; // the one custom section the host insists on
    bn(&m, meta, 32);
    if (m.full || s.full) { bad("the program is too large"); return false; }
    copy(out->wasm, m.b, m.n);
    out->size = m.n;
    return true;
}

// How many instructions a call should declare. The network charges for what is declared, at 300 stroops a million, and
// stops a call that needs more. Without loops the cost is bounded by the size of the program: the most expensive code
// found so far (an emit of an address) needs 920 a byte, including loading the module. tests/lang.py compares this with
// the real host on every call. With a loop there is no such bound, so this is a guess: 20 million more.
static u32 most_work(const program *p, const fn_plan *f) {
    return 1000000 + 1000 * (u32)p->size + (f->loops ? 20000000 : 0);
}
