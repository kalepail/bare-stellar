// The compiler on its own: barec IN.cable|IN.wire OUT.wasm
#include "base.h"
#include "sys.c"
#include "lang.c"
#include "xdr.c"
#include "wire.c"
static program P;
static wire W;
static char source[262144];
ENTRY {
    if (argc != 3) die("usage: barec IN.cable|IN.wire OUT.wasm");
    i64 n = read_file(argv[1], (u8 *)source, sizeof source);
    if (n < 0) die("cannot read the source file");
    usize len = str_len(argv[1]);
    if (len > 5 && str_eq(argv[1] + len - 5, ".wire")) {
        usize size = wire_compile(&W, source, (usize)n);
        if (!size) { print(argv[1]); print(":"); print_u64(W.line); print(": "); print(W.error); if (W.problem.n) { print(": "); put_all(1, W.problem.p, W.problem.n); } print("\n"); return 1; }
        int out = sys_create(argv[2]);
        if (out < 0 || !put_all(out, W.out, size)) die("cannot write the output file");
        sys_close(out);
        print_u64(size); print(" bytes\n");
        return 0;
    }
    if (!compile(&P, source, (usize)n)) { print(argv[1]); print(":"); print_u64(P.line); print(": "); print(P.error); print("\n"); return 1; }
    int fd = sys_create(argv[2]);
    if (fd < 0) die("cannot write the output file");
    put_all(fd, P.wasm, P.size);
    sys_close(fd);
    print_u64(P.size); print(" bytes\n");
    for (int f = 0; f < P.fns; f++) { // what each function touches, decided without running anything
        fn_plan *p = &P.fn[f];
        print("fn "); print(p->id.s); print(p->writes_instance ? " instance=write" : " instance=read");
        for (int i = 0; i < p->touches; i++) { print(p->touched[i].write ? " write=" : " read="); print_u64(p->touched[i].state); print("["); print_u64(p->touched[i].param); print("]"); }
        for (int i = 0; i < p->auths; i++) { print(" auth="); print_u64(p->auth[i]); }
        bool writes = p->writes_instance;
        for (int i = 0; i < p->touches; i++) writes |= p->touched[i].write;
        if (writes && !p->auths && !str_eq(p->id.s, "__constructor")) print(" anyone-can-write");
        print(" cpu="); print_u64(most_work(&P, p)); if (p->loops) print(" loops");
        print("\n");
    }
    return 0;
}
