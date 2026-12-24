// The whole vocabulary of this project. Nothing is included from anywhere: the build uses
// -nostdinc, so an #include of a system header is a compile error.
#ifndef BASE_H
#define BASE_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef short i16;
typedef unsigned int u32;
typedef int i32;
typedef unsigned long long u64;
typedef long long i64;
typedef unsigned __int128 u128;
typedef __SIZE_TYPE__ usize;
typedef _Bool bool;
#define true 1
#define false 0
#define null ((void *)0)
#define countof(a) (sizeof(a) / sizeof((a)[0]))

_Static_assert(sizeof(u32) == 4 && sizeof(u64) == 8 && sizeof(usize) >= 4, "32 or 64-bit target expected");

// The compiler may emit calls to these two even in freestanding mode, so they must exist by name.
void *memcpy(void *restrict d, const void *restrict s, usize n);
void *memset(void *d, int c, usize n);

static inline void copy(void *d, const void *s, usize n) { __builtin_memcpy(d, s, n); }
static inline void zero(void *d, usize n) { __builtin_memset(d, 0, n); }

// Zeroing the optimizer may not remove. For secrets.
static inline void wipe(void *d, usize n) {
    zero(d, n);
    __asm__ volatile("" : : "r"(d) : "memory");
}

// Constant time: does not reveal where two secrets differ.
static inline bool equal(const void *a, const void *b, usize n) {
    const u8 *x = a, *y = b;
    u8 diff = 0;
    for (usize i = 0; i < n; i++) diff |= x[i] ^ y[i];
    return diff == 0;
}

static inline usize str_len(const char *s) { usize n = 0; while (s[n]) n++; return n; }
static inline bool str_starts(const char *s, const char *prefix) { while (*prefix) if (*s++ != *prefix++) return false; return true; }
static inline bool str_eq(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

static inline u32 load32be(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static inline u64 load64be(const u8 *p) { return (u64)load32be(p) << 32 | load32be(p + 4); }
static inline u64 load64le(const u8 *p) { u64 v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | p[i]; return v; }
static inline void store32be(u8 *p, u32 v) { for (int i = 0; i < 4; i++) p[i] = (u8)(v >> (24 - 8 * i)); }
static inline void store64be(u8 *p, u64 v) { for (int i = 0; i < 8; i++) p[i] = (u8)(v >> (56 - 8 * i)); }
static inline void store64le(u8 *p, u64 v) { for (int i = 0; i < 8; i++) p[i] = (u8)(v >> (8 * i)); }

#endif
