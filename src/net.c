// TCP with deadlines, plus the smallest DNS lookup and HTTP GET that work.

static bool wait_for(int fd, short events, u64 deadline) {
    for (;;) {
        u64 now = now_ms();
        if (now >= deadline) return false;
        u64 left = deadline - now;
        sys_pollfd p = {fd, events, 0};
        if (sys_poll(&p, 1, left > 60000 ? 60000 : (int)left) > 0) return true; // on error or hangup the next call reports it
    }
}
static int tcp_connect(const u8 ip[4], u16 port, u64 deadline) { // the socket is non-blocking from here on
    u8 addr[16];
    int fd = sys_socket(1);
    if (fd < 0) return -1;
    sys_address(addr, ip, port);
    sys_nonblock(fd, true);
    if (sys_connect_raw(fd, addr, 16) == 0) return fd;
    if (wait_for(fd, SYS_POLLOUT, deadline) && sys_socket_error(fd) == 0) return fd;
    sys_close(fd);
    return -1;
}
static bool tcp_send(int fd, const void *data, usize n, u64 deadline) {
    const u8 *p = data;
    while (n) {
        if (!wait_for(fd, SYS_POLLOUT, deadline)) return false;
        i64 k = sys_send(fd, p, n);
        if (k > 0) { p += k; n -= (usize)k; }
        else if (sys_socket_error(fd) != 0) return false;
    }
    return true;
}
static i64 tcp_recv_some(int fd, void *data, usize cap, u64 deadline) { // bytes read, 0 at end of stream, -1 on error or timeout
    for (;;) {
        if (!wait_for(fd, SYS_POLLIN, deadline)) return -1;
        i64 k = sys_read(fd, data, cap);
        if (k >= 0) return k;
        if (sys_socket_error(fd) != 0) return -1;
    }
}

static bool parse_ip(u8 ip[4], const char *s) {
    for (int i = 0; i < 4; i++) {
        u32 v = 0;
        int digits = 0;
        for (; *s >= '0' && *s <= '9' && digits < 3; s++, digits++) v = v * 10 + (u32)(*s - '0');
        if (!digits || v > 255 || (i < 3 && *s++ != '.')) return false;
        ip[i] = (u8)v;
    }
    return *s == 0 || *s == '\n' || *s == ' ';
}
// One UDP question to the first IPv4 nameserver in /etc/resolv.conf (RFC 1035). The answer is not authenticated, and does
// not need to be: peers prove who they are with a signature, and what the store says is checked by hash.
static bool resolve(u8 ip[4], const char *host) {
    if (parse_ip(ip, host) || sys_lookup(ip, host)) return true;
    static u8 conf[4096];
    u8 server[4], addr[16], q[300], a[1500];
    bool found = false;
    i64 n = read_file("/etc/resolv.conf", conf, sizeof conf - 1);
    if (n <= 0) return false;
    conf[n] = 0;
    for (char *line = (char *)conf; *line && !found; ) {
        const char *key = "nameserver ";
        int i = 0;
        while (key[i] && line[i] == key[i]) i++;
        if (!key[i]) found = parse_ip(server, line + i);
        while (*line && *line != '\n') line++;
        if (*line) line++;
    }
    if (!found || str_len(host) > 253) return false;
    zero(q, 12);
    if (!sys_random(q, 2)) return false;
    q[2] = 1; q[5] = 1; // recursion desired, one question
    usize len = 12, label = len++;
    for (const char *h = host; ; h++) {
        if (*h && *h != '.') { q[len++] = (u8)*h; continue; }
        if (len - label - 1 == 0 || len - label - 1 > 63) return false;
        q[label] = (u8)(len - label - 1);
        if (!*h) break;
        label = len++;
    }
    static const u8 tail[5] = {0, 0, 1, 0, 1}; // root label, type A, class IN
    copy(q + len, tail, 5);
    len += 5;
    int fd = sys_socket(2);
    if (fd < 0) return false;
    sys_address(addr, server, 53);
    bool ok = false;
    for (int attempt = 0; attempt < 3 && !ok; attempt++) {
        if (sys_connect_raw(fd, addr, 16) != 0 || sys_write(fd, q, len) != (i64)len) break;
        if (!wait_for(fd, SYS_POLLIN, now_ms() + 2000)) continue;
        i64 got = sys_read(fd, a, sizeof a);
        if (got < (i64)len || a[0] != q[0] || a[1] != q[1] || (a[3] & 15)) continue;
        reader r = r_over(a + len, (usize)got - len); // answers follow the echoed question
        for (int left = a[6] << 8 | a[7]; left > 0 && !r.bad && !ok; left--) {
            for (;;) { // skip the name: labels, or a two-byte pointer
                const u8 *b = r_raw(&r, 1);
                if (!b || *b == 0) break;
                if (*b >= 0xc0) { r_raw(&r, 1); break; }
                r_raw(&r, *b);
            }
            const u8 *h = r_raw(&r, 10);
            const u8 *d = h ? r_raw(&r, (usize)(h[8] << 8 | h[9])) : null;
            if (d && h[1] == 1 && h[9] == 4 && h[8] == 0) { copy(ip, d, 4); ok = true; }
        }
    }
    sys_close(fd);
    return ok;
}

// HTTP/1.0 GET over plain TCP. Leaves the socket at the first byte of the body.
typedef struct { int fd; u64 deadline; u8 buf[16384]; usize pos, len; u64 received; } http_stream;

static int http_next(http_stream *h) { // next byte, or -1
    if (h->pos == h->len) {
        i64 k = tcp_recv_some(h->fd, h->buf, sizeof h->buf, h->deadline);
        if (k <= 0) return -1;
        h->pos = 0;
        h->len = (usize)k;
        h->received += (u64)k;
    }
    return h->buf[h->pos++];
}
// The status, or 0 without an answer. If it is 200, the body can be read.
static int http_get(http_stream *h, const char *host, u16 port, const char *path, u64 deadline) {
    u8 ip[4];
    char req[600];
    usize n = 0;
    const char *parts[] = {"GET ", path, " HTTP/1.0\r\nHost: ", host, "\r\n\r\n"};
    for (usize i = 0; i < countof(parts); i++) {
        usize k = str_len(parts[i]);
        if (n + k > sizeof req) return 0;
        copy(req + n, parts[i], k);
        n += k;
    }
    *h = (http_stream){.fd = -1, .deadline = deadline};
    if (!resolve(ip, host) || (h->fd = tcp_connect(ip, port, deadline)) < 0) return 0;
    int status = 0;
    if (tcp_send(h->fd, req, n, deadline)) {
        for (int i = 0; i < 12; i++) { int c = http_next(h); if (c < 0) { status = 0; break; } if (i > 8) status = 10 * status + c - '0'; }
        if (status == 200)
            for (int newlines = 0, c; (c = http_next(h)) >= 0; ) {
                if (c == '\n') { if (++newlines == 2) return status; }
                else if (c != '\r') newlines = 0;
            }
    }
    sys_close(h->fd);
    h->fd = -1;
    return status == 200 ? 0 : status;                          // 200, but it ended before the body
}
