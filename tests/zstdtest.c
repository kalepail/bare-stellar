// src/zstd.c on its own, for ledgers.py: unpacks files, or damaged copies of them, built with a hosted compiler and its sanitizers.
//   zstdtest FILE...            writes FILE.out, or says that it could not
//   zstdtest -N FILE...         N damaged copies of each. Whatever they hold, it has to end, within its buffers
#include <stdio.h>
#include <stdlib.h>
#include "../src/base.h"
typedef struct { const u8 *p, *end; } http_stream;
static int http_next(http_stream *h) { return h->p < h->end ? *h->p++ : -1; }
#include "../src/zstd.c"

static u64 seed = 88172645463325252;
static u32 any(u32 n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (u32)(seed >> 20) % n; }

int main(int argc, char **argv) {
    static u8 file[8 << 20];
    const int copies = argc > 1 && argv[1][0] == '-' ? atoi(argv[1] + 1) : 0;
    int bad = 0; long whole = 0, broken = 0;
    for (int i = copies ? 2 : 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        const usize n = f ? fread(file, 1, sizeof file, f) : 0;
        if (f) fclose(f);
        if (!copies) {
            u8 *out = malloc(16 << 20);
            http_stream in = {file, file + n};
            const i64 got = zstd_read(&in, out, 16 << 20);
            char name[1000]; snprintf(name, sizeof name, "%s.out", argv[i]);
            if (got < 0) { printf("cannot unpack %s\n", argv[i]); bad = 1; }
            else { f = fopen(name, "wb"); fwrite(out, 1, (usize)got, f); fclose(f); }
            free(out);
        } else for (int k = 0; k < copies; k++) {
            usize m = any(4) ? n : any((u32)n + 1), cap = any(3) ? 2 << 20 : any(1 << 17); // cut off, or with too little room
            u8 *in = malloc(m + 1), *out = malloc(cap + 1);
            copy(in, file, m);
            for (u32 d = any(5); m && d--; ) in[any(3) ? any((u32)m) : any(m < 64 ? (u32)m : 64)] = any(2) ? (u8)any(256) : in[any((u32)m)];
            http_stream h = {in, in + m};
            if (zstd_read(&h, out, cap) < 0) broken++; else whole++;
            free(in); free(out);
        }
    }
    if (copies) printf("%ld damaged copies refused, %ld unpacked to something\n", broken, whole);
    return bad;
}
