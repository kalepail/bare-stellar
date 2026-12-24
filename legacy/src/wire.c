// The wire language: the smallest notation we found that still reads like a program. lang/WIRE.md describes it.
//
//   use NAME MODULE EXPORT ARITY    a host function, by its real name
//   op NAME HEX ARITY               raw instructions that take ARITY words and leave one
//   test NAME HEX ARITY             the same, but they leave a truth value, which only `if` can use
//   let NAME LITERAL                a constant
//   var NAME                        a variable, 0 at the start of every call
//   mem NAME                        64 KB of memory, all 0 at the start of every call. Stellar wants it to be called memory
//   def NAME PARAMS = BODY          a function
//   rec NAME PARAMS = BODY          a function that can start over with `again`
//   pub NAME PARAMS = BODY          a function that anyone can call. pub NAME = F exports F itself and adds no code
//
//   BODY: EXPR ; EXPR ...           all but the last are only done, not used. Also: set NAME EXPR ; BODY
//   EXPR: a literal, a name, F and its arguments, if TEST A B, again ARGS, ( BODY )
//   literals: 7, 7u (a u32 as contracts see it), 'name (a symbol of up to 9 characters)
//
// Every value is one 64-bit word. Without `mem` there is no memory, so nothing to corrupt. What a program costs is what it says:
// nothing is added, and one line can be read as the bytes it becomes. The compiler knows nothing about Stellar except the
// 32 bytes every contract has to carry. A second compiler, lang/wire/wire.wire, is written in the language itself.

enum { W_USE = 1, W_OP, W_TEST, W_LET, W_VAR, W_MEM, W_DEF, W_REC, W_PUB };
enum { WIRE_MAX = 65536, WIRE_NAMES = 256 };
typedef struct { const char *p; usize n; } word;
typedef struct { word name, value; u32 kind, index, arity, first; bool used, alias; } wire_name; // first: of its parameters, in params[]
typedef struct {
    const char *at, *end, *error;
    u32 line, names, params, types, imports, vars, fns, depth, bytes;
    word tok, param[WIRE_NAMES], problem;
    i32 type_of[16];
    wire_name name[WIRE_NAMES], *self, *mem;
    u8 out[WIRE_MAX], sec[WIRE_MAX], code[WIRE_MAX];
    writer w;
} wire;

static void wire_fail(wire *z, const char *why) { if (!z->error) { z->error = why; z->problem = z->tok; } }
static bool word_is(word a, const char *s) { return a.n == str_len(s) && equal(a.p, s, a.n); }
static bool same_word(word a, word b) { return a.n == b.n && equal(a.p, b.p, a.n); }
static bool wire_next(wire *z) {
    for (; z->at < z->end; z->at++) {
        if (*z->at == '\n') z->line++;
        if (*z->at == '#') { while (z->at + 1 < z->end && z->at[1] != '\n') z->at++; continue; }
        if (*z->at > ' ') break;
    }
    const char *p = z->at;
    if (p < z->end && (*p == '(' || *p == ')' || *p == ';')) z->at++;
    else while (z->at < z->end && *z->at > ' ' && *z->at != '(' && *z->at != ')' && *z->at != ';' && *z->at != '#') z->at++;
    z->tok = (word){p, (usize)(z->at - p)};
    return z->tok.n != 0;
}
static u32 wire_kind(word t) {
    static const char *const K[] = {"use", "op", "test", "let", "var", "mem", "def", "rec", "pub"};
    for (u32 i = 0; i < 9; i++) if (word_is(t, K[i])) return i + 1;
    return 0;
}
static void w_byte(writer *w, u32 b) { u8 x = (u8)b; if (w->len < w->cap) w->p[w->len++] = x; else w->bad = true; }
static void w_leb(writer *w, u32 v) { while (v > 127) { w_byte(w, v | 128); v >>= 7; } w_byte(w, v); }
static void w_const(writer *w, i64 v) { // i64.const, signed LEB128
    w_byte(w, 0x42);
    for (;; v >>= 7) { bool last = v == (i64)((u64)v << 57) >> 57; w_byte(w, ((u32)v & 127) | (last ? 0 : 128)); if (last) return; }
}
static void w_part(writer *w, const u8 *p, usize n) { for (usize i = 0; i < n; i++) w_byte(w, p[i]); }

static bool wire_literal(wire *z, word t) {
    u64 v = 0;
    usize i = 0;
    if (t.n > 1 && t.p[0] == '\'') { // six bits a character, then the tag for a short symbol
        for (i = 1; i < t.n; i++) {
            char c = t.p[i];
            u32 k = c == '_' ? 1 : digit(c) ? (u32)(c - '0') + 2 : c >= 'A' && c <= 'Z' ? (u32)(c - 'A') + 12 : c >= 'a' && c <= 'z' ? (u32)(c - 'a') + 38 : 0;
            if (!k || t.n > 10) { wire_fail(z, "a symbol is 1 to 9 letters, digits or _"); return true; }
            v = v << 6 | k;
        }
        w_const(&z->w, (i64)(v << 8 | 14));
        return true;
    }
    for (; i < t.n && digit(t.p[i]); i++) { if (v > 922337203685477579ull) { wire_fail(z, "that number is too large"); return true; } v = v * 10 + (u32)(t.p[i] - '0'); }
    if (!i || i + 1 < t.n || (i < t.n && t.p[i] != 'u')) return false;
    if (i < t.n) { if (v >> 32) wire_fail(z, "that is not a u32"); v = v << 32 | 4; }
    w_const(&z->w, (i64)v);
    return true;
}
static wire_name *wire_find(wire *z, word t) { for (u32 i = 0; i < z->names; i++) if (z->name[i].kind != W_PUB && same_word(z->name[i].name, t)) return &z->name[i]; return null; }
static bool wire_need(wire *z, const char *s) { if (!wire_next(z) || !word_is(z->tok, s)) { wire_fail(z, s[0] == ')' ? "expected )" : s[0] == '=' ? "expected =" : "expected ;"); return false; } return true; }

static u32 wire_param(wire *z, word t) { u32 i = 0; while (i < z->self->arity && !same_word(t, z->param[z->self->first + i])) i++; return i; }

static bool wire_body(wire *z);
static bool wire_expr(wire *z) { // true if what it leaves is a truth value
    if (z->error) return false;
    if (++z->depth > 200) { wire_fail(z, "nested too deeply"); return false; }
    bool truth = false;
    if (!wire_next(z)) wire_fail(z, "the program ends in the middle of something");
    else if (word_is(z->tok, "(")) { truth = wire_body(z); wire_need(z, ")"); }
    else if (word_is(z->tok, "if")) {
        if (!wire_expr(z)) wire_fail(z, "`if` needs a test");
        w_byte(&z->w, 0x04); w_byte(&z->w, 0x7e); z->bytes++;
        if (wire_expr(z)) wire_fail(z, "a test can only be used by `if`");
        w_byte(&z->w, 0x05);
        if (wire_expr(z)) wire_fail(z, "a test can only be used by `if`");
        w_byte(&z->w, 0x0b); z->bytes--;
    } else if (word_is(z->tok, "again")) {
        if (z->self->kind != W_REC) wire_fail(z, "`again` only works in a `rec`");
        for (u32 i = 0; i < z->self->arity; i++) if (wire_expr(z)) wire_fail(z, "a test can only be used by `if`");
        for (u32 i = z->self->arity; i--; ) { w_byte(&z->w, 0x21); w_leb(&z->w, i); }
        w_byte(&z->w, 0x0c); w_leb(&z->w, z->bytes);
    } else {
        word t = z->tok;
        u32 param = wire_param(z, t);
        bool local = param < z->self->arity;
        wire_name *n = local ? null : wire_find(z, t);
        if (local) { w_byte(&z->w, 0x20); w_leb(&z->w, param); }
        else if (n && n->kind == W_LET) { n->used = true; wire_literal(z, n->value); }
        else if (n && n->kind == W_VAR) { n->used = true; w_byte(&z->w, 0x23); w_leb(&z->w, n->index); }
        else if (n && n->kind != W_MEM) {
            n->used = true;
            for (u32 i = 0; i < n->arity; i++) if (wire_expr(z)) wire_fail(z, "a test can only be used by `if`");
            if (n->kind == W_OP || n->kind == W_TEST) {
                for (usize i = 0; i + 1 < n->value.n; i += 2) w_byte(&z->w, (u32)(hex_digit(n->value.p[i]) << 4 | hex_digit(n->value.p[i + 1])));
                truth = n->kind == W_TEST;
            } else { w_byte(&z->w, 0x10); w_leb(&z->w, n->index + (n->kind == W_USE ? 0 : z->imports)); }
        } else if (!wire_literal(z, t)) wire_fail(z, "nothing has that name");
    }
    z->depth--;
    return truth;
}
static bool wire_body(wire *z) { // the same
    while (!z->error) {
        const char *back = z->at;
        u32 line = z->line;
        wire_next(z);
        if (word_is(z->tok, "set")) {
            wire_next(z);
            wire_name *n = wire_find(z, z->tok);
            if (!n || n->kind != W_VAR || wire_param(z, z->tok) < z->self->arity) { wire_fail(z, "`set` needs a variable"); return false; }
            if (wire_expr(z)) wire_fail(z, "a test can only be used by `if`");
            w_byte(&z->w, 0x24); w_leb(&z->w, n->index);
            wire_need(z, ";");
            continue;
        }
        z->at = back; z->line = line;
        bool truth = wire_expr(z);
        back = z->at; line = z->line;
        if (!wire_next(z) || !word_is(z->tok, ";")) { z->at = back; z->line = line; return truth; }
        w_byte(&z->w, 0x1a);
    }
    return false;
}
// First pass: every name, so that functions can call ones defined further down.
static void wire_names(wire *z) {
    for (wire_next(z); z->tok.n && !z->error; ) {
        u32 kind = wire_kind(z->tok);
        if (!kind) { wire_fail(z, "expected use, op, test, let, var, def, rec or pub"); return; }
        if (z->names == WIRE_NAMES) { wire_fail(z, "too many names"); return; }
        wire_name *n = &z->name[z->names];
        zero(n, sizeof *n);
        wire_next(z);
        n->kind = kind;
        n->name = word_is(z->tok, "\"\"") ? (word){z->tok.p, 0} : z->tok;
        if (!z->tok.n || wire_kind(z->tok) || (n->name.n == 0 && kind != W_PUB)) wire_fail(z, "expected a name");
        if (kind != W_PUB && wire_find(z, z->tok)) wire_fail(z, "that name is taken");
        if (kind == W_PUB) for (u32 i = 0; i < z->names; i++) if (z->name[i].kind == W_PUB && same_word(z->name[i].name, n->name)) wire_fail(z, "that name is taken");
        if (kind <= W_LET) { // use NAME MODULE EXPORT ARITY, op NAME HEX ARITY, let NAME LITERAL
            wire_next(z); n->value = z->tok;
            if (kind == W_USE) { wire_next(z); n->first = (u8)z->tok.p[0]; if (n->value.n != 1 || z->tok.n != 1) wire_fail(z, "a host function's module and name are one character each"); }
            if (kind == W_OP || kind == W_TEST) { bool hex = n->value.n && !(n->value.n & 1); for (usize i = 0; i < n->value.n; i++) hex &= hex_digit(n->value.p[i]) >= 0; if (!hex) wire_fail(z, "expected instructions in hex"); }
            if (kind != W_LET) { wire_next(z); n->arity = z->tok.n == 1 && digit(z->tok.p[0]) ? (u32)(z->tok.p[0] - '0') : 10; if (n->arity == 10) wire_fail(z, "expected a number of arguments, 0 to 9"); }
            if (kind == W_LET) { if (!wire_literal(z, z->tok)) wire_fail(z, "expected a number or a symbol"); z->w.len = 0; }
            if (kind == W_USE) n->index = z->imports++;
            wire_next(z);
            if (z->tok.n && !wire_kind(z->tok)) wire_fail(z, "expected a new definition");
        } else if (kind == W_VAR) { n->index = z->vars++; wire_next(z); }
        else if (kind == W_MEM) { if (z->mem) wire_fail(z, "there is only one memory"); z->mem = n; n->used = true; wire_next(z); if (z->tok.n && !wire_kind(z->tok)) wire_fail(z, "expected a new definition"); }
        else {
            n->first = z->params;
            while (wire_next(z) && !word_is(z->tok, "=") && !z->error) {
                for (u32 i = n->first; i < z->params; i++) if (same_word(z->param[i], z->tok)) wire_fail(z, "that name is taken");
                if (z->params == WIRE_NAMES || n->arity == 9 || wire_kind(z->tok)) wire_fail(z, "expected ="); else { z->param[z->params++] = z->tok; n->arity++; }
            }
            if (!z->tok.n) wire_fail(z, "expected =");
            n->value = (word){z->at, z->line}; // where the body starts
            wire_next(z);
            u32 words = 0;
            for (; z->tok.n && !wire_kind(z->tok); words++) wire_next(z);
            n->alias = kind == W_PUB && !n->arity && words == 1; // pub NAME = F: another name for F, which needs no code of its own
            if (!n->alias) n->index = z->fns++;
        }
        z->names++;
    }
}
static u32 wire_type(wire *z, u32 arity) { if (z->type_of[arity] < 0) z->type_of[arity] = (i32)z->types++; return (u32)z->type_of[arity]; }
static void wire_section(wire *z, writer *out, u32 id) { if (!z->w.len) return; w_byte(out, id); w_leb(out, (u32)z->w.len); w_part(out, z->w.p, z->w.len); z->w.len = 0; }

static usize wire_compile(wire *z, const char *source, usize size) { // the size of z->out, or 0
    static const u8 HEAD[8] = {0, 'a', 's', 'm', 1};
    static const u8 META[32] = {0, 30, 17, 'c', 'o', 'n', 't', 'r', 'a', 'c', 't', 'e', 'n', 'v', 'm', 'e', 't', 'a', 'v', '0', 0, 0, 0, 0, 0, 0, 0, 30};
    writer out = {.p = z->out, .cap = sizeof z->out}, code = {.p = z->code, .cap = sizeof z->code};
    z->at = source; z->end = source + size; z->line = 1; z->error = null;
    z->names = z->params = z->types = z->imports = z->vars = z->fns = z->depth = z->bytes = 0;
    for (int i = 0; i < 16; i++) z->type_of[i] = -1;
    z->mem = null;
    z->w = (writer){.p = z->sec, .cap = sizeof z->sec};
    wire_names(z);
    u32 pubs = 0;
    for (u32 i = 0; i < z->names; i++) { wire_name *n = &z->name[i]; if (n->kind == W_USE || (n->kind >= W_DEF && !n->alias)) wire_type(z, n->arity); pubs += n->kind == W_PUB; }
    for (u32 i = 0; i < z->names && !z->error; i++) { // the functions, first into their own buffer
        wire_name *n = &z->name[i];
        if (n->kind < W_DEF) continue;
        z->self = n; z->at = n->value.p; z->line = (u32)n->value.n;
        if (n->alias) {
            wire_next(z);
            wire_name *f = wire_find(z, z->tok);
            if (!f || (f->kind != W_USE && f->kind != W_DEF && f->kind != W_REC)) { wire_fail(z, "only a function can be exported by its name alone; put anything else in parentheses"); break; }
            f->used = true;
            n->index = f->index + (f->kind == W_USE ? 0 : z->imports); n->arity = f->arity;
            continue;
        }
        w_byte(&z->w, 0);
        if (n->kind == W_REC) { w_byte(&z->w, 0x03); w_byte(&z->w, 0x7e); }
        if (wire_body(z)) wire_fail(z, "a test can only be used by `if`");
        if (n->kind == W_REC) w_byte(&z->w, 0x0b);
        w_byte(&z->w, 0x0b);
        if (!z->error && wire_next(z) && !wire_kind(z->tok)) wire_fail(z, "too many arguments, or a missing ;");
        n->index += n->kind == W_PUB ? z->imports : 0;
        w_leb(&code, (u32)z->w.len); w_part(&code, z->w.p, z->w.len); z->w.len = 0;
    }
    for (u32 i = 0; i < z->names && !z->error; i++) if (z->name[i].kind < W_PUB && !z->name[i].used && z->name[i].kind != W_OP && z->name[i].kind != W_TEST && z->name[i].kind != W_LET) { z->tok = z->name[i].name; z->line = 0; wire_fail(z, "never used, and it would cost bytes"); }
    if (!z->error && !pubs) { z->line = 0; z->tok.n = 0; wire_fail(z, "nothing is exported, so nobody could call it"); }
    if (z->error) return 0;
    w_part(&out, HEAD, 8);
    w_leb(&z->w, z->types);
    for (u32 t = 0; t < z->types; t++) for (u32 a = 0; a < 16; a++) if (z->type_of[a] == (i32)t) { w_byte(&z->w, 0x60); w_leb(&z->w, a); for (u32 i = 0; i < a; i++) w_byte(&z->w, 0x7e); w_byte(&z->w, 1); w_byte(&z->w, 0x7e); }
    wire_section(z, &out, 1);
    if (z->imports) w_leb(&z->w, z->imports);
    for (u32 i = 0; i < z->names; i++) { wire_name *n = &z->name[i]; if (n->kind == W_USE) { w_byte(&z->w, 1); w_byte(&z->w, (u8)n->value.p[0]); w_byte(&z->w, 1); w_byte(&z->w, n->first); w_byte(&z->w, 0); w_leb(&z->w, wire_type(z, n->arity)); } }
    wire_section(z, &out, 2);
    if (z->fns) w_leb(&z->w, z->fns);
    for (u32 i = 0; i < z->names; i++) { wire_name *n = &z->name[i]; if (n->kind >= W_DEF && !n->alias) w_leb(&z->w, wire_type(z, n->arity)); }
    wire_section(z, &out, 3);
    if (z->mem) { static const u8 M[3] = {1, 0, 1}; w_part(&z->w, M, 3); } // one page, and it could grow
    wire_section(z, &out, 5);
    if (z->vars) w_leb(&z->w, z->vars);
    for (u32 i = 0; i < z->vars; i++) { static const u8 G[5] = {0x7e, 1, 0x42, 0, 0x0b}; w_part(&z->w, G, 5); }
    wire_section(z, &out, 6);
    w_leb(&z->w, pubs + (z->mem != null));
    if (z->mem) { w_leb(&z->w, (u32)z->mem->name.n); w_part(&z->w, (const u8 *)z->mem->name.p, z->mem->name.n); w_byte(&z->w, 2); w_byte(&z->w, 0); }
    for (u32 i = 0; i < z->names; i++) { wire_name *n = &z->name[i]; if (n->kind == W_PUB) { w_leb(&z->w, (u32)n->name.n); w_part(&z->w, (const u8 *)n->name.p, n->name.n); w_byte(&z->w, 0); w_leb(&z->w, n->index); } }
    wire_section(z, &out, 7);
    if (z->fns) { w_leb(&z->w, z->fns); w_part(&z->w, code.p, code.len); }
    wire_section(z, &out, 10);
    w_part(&out, META, 32);
    if (out.bad || code.bad || z->w.bad) { wire_fail(z, "the program is too large"); return 0; }
    return out.len;
}
