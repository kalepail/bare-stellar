// The operating system, all of it. Nothing else in the project touches the outside world.
//   Linux: raw syscalls and our own _start, so the binary is static and links nothing.
//   macOS: the kernel's syscall numbers are private and Apple only guarantees libSystem, so the same
//          calls go through it. They are declared here by hand; no header is involved.
//   wasm:  a web page has no kernel, so wallet/public/run.js plays one. poll is the only call that waits.

enum { SYS_RDONLY = 0, SYS_POLLIN = 1, SYS_POLLOUT = 4 };
typedef struct { i32 fd; short events, revents; } sys_pollfd;
typedef struct { i64 sec, nsec; } sys_timespec;

#ifdef __APPLE__

extern _Noreturn void _exit(int);
extern i64 read(int, void *, usize), write(int, const void *, usize);
extern int open(const char *, int, ...), close(int), socket(int, int, int), connect(int, const void *, u32);
extern int poll(sys_pollfd *, u32, int), fcntl(int, int, ...), getentropy(void *, usize), clock_gettime(int, sys_timespec *);
extern int getsockopt(int, int, int, void *, u32 *), setsockopt(int, int, int, const void *, u32);

enum { O_CREATE_NEW = 0x0001 | 0x0200 | 0x0800, O_NONBLOCK_FLAG = 4, SOL_SOCKET_ = 0xffff, SO_ERROR_ = 0x1007, SO_NOSIGPIPE_ = 0x1022 };

static _Noreturn void sys_exit(int code) { _exit(code); }
static i64 sys_read(int fd, void *p, usize n) { return read(fd, p, n); }
static i64 sys_write(int fd, const void *p, usize n) { return write(fd, p, n); }
static i64 sys_send(int fd, const void *p, usize n) { return write(fd, p, n); } // SO_NOSIGPIPE below makes this safe on sockets
static int sys_open_read(const char *path) { return open(path, SYS_RDONLY); }
static int sys_create_private(const char *path) { return open(path, O_CREATE_NEW, 0600); } // fails if it exists
static void sys_close(int fd) { close(fd); }
static bool sys_sync(int fd) { return fcntl(fd, 51) == 0; } // F_FULLFSYNC
static int sys_poll(sys_pollfd *p, u32 n, int ms) { return poll(p, n, ms); }
static bool sys_random(void *p, usize n) { return getentropy(p, n) == 0; } // n <= 256
static void sys_clock(int id, sys_timespec *t) { clock_gettime(id ? 6 : 0, t); }
static int sys_socket(int type) {
    int fd = socket(2, type, 0), one = 1;
    if (fd >= 0) setsockopt(fd, SOL_SOCKET_, SO_NOSIGPIPE_, &one, 4);
    return fd;
}
static int sys_connect_raw(int fd, const void *a, u32 n) { return connect(fd, a, n); }
static void sys_nonblock(int fd, bool on) { fcntl(fd, 4, on ? O_NONBLOCK_FLAG : 0); }
static int sys_socket_error(int fd) { int e = -1; u32 n = 4; return getsockopt(fd, SOL_SOCKET_, SO_ERROR_, &e, &n) ? -1 : e; }
static void sys_address(u8 a[16], const u8 ip[4], u16 port) {
    zero(a, 16);
    a[0] = 16; a[1] = 2; a[2] = (u8)(port >> 8); a[3] = (u8)port; // BSD keeps a length byte first
    copy(a + 4, ip, 4);
}
#define ENTRY int main(int argc, char **argv)

#elif defined(__linux__)

#if defined(__aarch64__)
enum { NR_openat = 56, NR_close = 57, NR_read = 63, NR_write = 64, NR_ppoll = 73, NR_fsync = 82, NR_exit_group = 94, NR_clock_gettime = 113,
       NR_socket = 198, NR_connect = 203, NR_getsockopt = 209, NR_sendto = 206, NR_getrandom = 278, NR_fcntl = 25 };
static i64 syscall6(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    register i64 x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register i64 x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
__asm__(".globl _start\n_start:\n mov x29, #0\n mov x0, sp\n and sp, x0, #-16\n bl start_c\n");
#elif defined(__x86_64__)
enum { NR_openat = 257, NR_close = 3, NR_read = 0, NR_write = 1, NR_ppoll = 271, NR_fsync = 74, NR_exit_group = 231, NR_clock_gettime = 228,
       NR_socket = 41, NR_connect = 42, NR_getsockopt = 55, NR_sendto = 44, NR_getrandom = 318, NR_fcntl = 72 };
static i64 syscall6(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    register i64 r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f;
    i64 r;
    __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return r;
}
__asm__(".globl _start\n_start:\n xor %rbp, %rbp\n mov %rsp, %rdi\n and $-16, %rsp\n call start_c\n");
#endif

static _Noreturn void sys_exit(int code) { for (;;) syscall6(NR_exit_group, code, 0, 0, 0, 0, 0); }
static i64 sys_read(int fd, void *p, usize n) { return syscall6(NR_read, fd, (i64)p, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *p, usize n) { return syscall6(NR_write, fd, (i64)p, (i64)n, 0, 0, 0); }
static i64 sys_send(int fd, const void *p, usize n) { return syscall6(NR_sendto, fd, (i64)p, (i64)n, 0x4000, 0, 0); } // MSG_NOSIGNAL: a peer that hangs up must not kill us
static int sys_open_read(const char *path) { return (int)syscall6(NR_openat, -100, (i64)path, 0, 0, 0, 0); }
static int sys_create_private(const char *path) { return (int)syscall6(NR_openat, -100, (i64)path, 1 | 0100 | 0200, 0600, 0, 0); }
static void sys_close(int fd) { syscall6(NR_close, fd, 0, 0, 0, 0, 0); }
static bool sys_sync(int fd) { return syscall6(NR_fsync, fd, 0, 0, 0, 0, 0) == 0; }
static int sys_poll(sys_pollfd *p, u32 n, int ms) {
    sys_timespec t = {ms / 1000, (i64)(ms % 1000) * 1000000};
    return (int)syscall6(NR_ppoll, (i64)p, n, ms < 0 ? 0 : (i64)&t, 0, 0, 0);
}
static bool sys_random(void *p, usize n) { return syscall6(NR_getrandom, (i64)p, (i64)n, 0, 0, 0, 0) == (i64)n; }
static void sys_clock(int id, sys_timespec *t) { syscall6(NR_clock_gettime, id, (i64)t, 0, 0, 0, 0); }
static int sys_socket(int type) { return (int)syscall6(NR_socket, 2, type, 0, 0, 0, 0); }
static int sys_connect_raw(int fd, const void *a, u32 n) { return (int)syscall6(NR_connect, fd, (i64)a, n, 0, 0, 0); }
static void sys_nonblock(int fd, bool on) { syscall6(NR_fcntl, fd, 4, on ? 04000 : 0, 0, 0, 0); }
static int sys_socket_error(int fd) { int e = -1; u32 n = 4; return syscall6(NR_getsockopt, fd, 1, 4, (i64)&e, (i64)&n, 0) < 0 ? -1 : e; }
static void sys_address(u8 a[16], const u8 ip[4], u16 port) {
    zero(a, 16);
    a[0] = 2; a[2] = (u8)(port >> 8); a[3] = (u8)port;
    copy(a + 4, ip, 4);
}
void *memcpy(void *restrict d, const void *restrict s, usize n) {
    u8 *a = d; const u8 *b = s;
    for (usize i = 0; i < n; i++) { a[i] = b[i]; __asm__ volatile("" : : : "memory"); } // keeps this from becoming a call to itself
    return d;
}
void *memset(void *d, int c, usize n) {
    u8 *a = d;
    for (usize i = 0; i < n; i++) { a[i] = (u8)c; __asm__ volatile("" : : : "memory"); }
    return d;
}
static int start_main(int, char **);
__attribute__((used)) _Noreturn void start_c(i64 *sp) { sys_exit(start_main((int)sp[0], (char **)(sp + 1))); }
#define ENTRY static int start_main(int argc, char **argv)

#elif defined(__wasm__)

#define FROM_PAGE(name) __attribute__((import_module("sys"), import_name(name))) extern
FROM_PAGE("exit") _Noreturn void sys_exit(int code);
FROM_PAGE("open") int sys_open_read(const char *path);
FROM_PAGE("create") int sys_create_private(const char *path);
FROM_PAGE("read") i32 page_read(int fd, void *p, usize n);
FROM_PAGE("write") i32 page_write(int fd, const void *p, usize n);
FROM_PAGE("close") void sys_close(int fd);
FROM_PAGE("poll") int sys_poll(sys_pollfd *p, u32 n, int ms);
FROM_PAGE("random") void page_random(void *p, usize n);
FROM_PAGE("clock") double page_clock(int id); // in milliseconds
FROM_PAGE("lookup") bool resolve(u8 ip[4], const char *host); // a page may not ask DNS, so these are not real addresses. Everywhere else: net.c
FROM_PAGE("socket") int sys_socket(int type);
FROM_PAGE("connect") int sys_connect_raw(int fd, const void *a, u32 n);
FROM_PAGE("error") int sys_socket_error(int fd);
static i64 sys_read(int fd, void *p, usize n) { return page_read(fd, p, n); }
static i64 sys_write(int fd, const void *p, usize n) { return page_write(fd, p, n); }
static i64 sys_send(int fd, const void *p, usize n) { return page_write(fd, p, n); }
static bool sys_random(void *p, usize n) { page_random(p, n); return true; }
static void sys_clock(int id, sys_timespec *t) { i64 ms = (i64)page_clock(id); *t = (sys_timespec){ms / 1000, ms % 1000 * 1000000}; }
static void sys_nonblock(int fd, bool on) { (void)fd; (void)on; }
static bool sys_sync(int fd) { (void)fd; return true; }
static void sys_address(u8 a[16], const u8 ip[4], u16 port) { zero(a, 16); a[2] = (u8)(port >> 8); a[3] = (u8)port; copy(a + 4, ip, 4); }
u128 __multi3(u128 a, u128 b) { // wasm cannot multiply to 128 bits, so the compiler asks for this
    u64 x = (u64)a, y = (u64)b, x0 = (u32)x, x1 = x >> 32, y0 = (u32)y, y1 = y >> 32;
    u64 p = x0 * y0, q = x1 * y0 + (p >> 32), r = x0 * y1 + (u32)q;
    return (u128)(x1 * y1 + (q >> 32) + (r >> 32) + (u64)(a >> 64) * y + x * (u64)(b >> 64)) << 64 | (r << 32 | (u32)p);
}
#define ENTRY __attribute__((export_name("main"))) int entry(int argc, char **argv)

#endif

// ---- built only from the calls above -----------------------------------------------------------

static bool sys_sync_dir(const char *path) { // flushes the directory that holds path
#ifdef __wasm__
    (void)path; return true;
#else
    const char *slash = null;
    for (const char *p = path; *p; p++) if (*p == '/') slash = p;
    char dir[4096];
    const usize n = !slash || slash == path ? 1 : (usize)(slash - path);
    if (n >= sizeof dir) return false;
    if (!slash) dir[0] = '.'; else copy(dir, path, n);
    dir[n] = 0;
    int fd = sys_open_read(dir);
    if (fd < 0) return false;
    bool ok = sys_sync(fd);
    sys_close(fd);
    return ok;
#endif
}

static u64 now_seconds(void) { sys_timespec t = {0}; sys_clock(0, &t); return (u64)t.sec; }           // wall clock
static u64 now_ms(void) { sys_timespec t = {0}; sys_clock(1, &t); return (u64)t.sec * 1000 + (u64)t.nsec / 1000000; } // monotonic

static bool put_all(int fd, const void *p, usize n) {
    const u8 *b = p;
    while (n) { i64 k = sys_write(fd, b, n); if (k <= 0) return false; b += k; n -= (usize)k; }
    return true;
}
static void print(const char *s) { put_all(1, s, str_len(s)); }
static void print_u64(u64 v) { char b[20]; int i = 20; do b[--i] = (char)('0' + v % 10); while (v /= 10); put_all(1, b + i, (usize)(20 - i)); }
static void print_i64(i64 v) { if (v < 0) print("-"); print_u64(v < 0 ? 0 - (u64)v : (u64)v); }
static void print_hex(const void *p, usize n) {
    const u8 *b = p;
    char out[128];
    while (n) {
        usize k = n < 64 ? n : 64;
        for (usize i = 0; i < k; i++) { out[2 * i] = "0123456789abcdef"[b[i] >> 4]; out[2 * i + 1] = "0123456789abcdef"[b[i] & 15]; }
        put_all(1, out, 2 * k);
        b += k; n -= k;
    }
}
static _Noreturn void stop(int code, const char *why) { put_all(2, "error: ", 7); put_all(2, why, str_len(why)); put_all(2, "\n", 1); sys_exit(code); }
static _Noreturn void die(const char *why) { stop(1, why); }

static i64 read_file(const char *path, u8 *buf, usize cap) { // whole file, or -1 if missing or larger than cap
    int fd = sys_open_read(path);
    if (fd < 0) return -1;
    usize n = 0;
    for (;;) {
        u8 extra;
        i64 k = n < cap ? sys_read(fd, buf + n, cap - n) : sys_read(fd, &extra, 1);
        if (k == 0) break;
        if (k < 0 || n == cap) { sys_close(fd); return -1; }
        n += (usize)k;
    }
    sys_close(fd);
    return (i64)n;
}
static int hex_digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static i64 parse_hex(u8 *out, usize cap, const char *s) { // byte count, or -1 if malformed
    usize n = 0;
    for (; *s; s += 2, n++) {
        int a = hex_digit(s[0]), b = s[1] ? hex_digit(s[1]) : -1;
        if (a < 0 || b < 0 || n == cap) return -1;
        out[n] = (u8)(a << 4 | b);
    }
    return (i64)n;
}
static bool parse_u64(u64 *out, const char *s) {
    u64 v = 0;
    if (!*s) return false;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || v > (~0ull - (u64)(*s - '0')) / 10) return false;
        v = v * 10 + (u64)(*s - '0');
    }
    *out = v;
    return true;
}
