// The peer-to-peer connection: one TCP socket straight to a validator. See spec/01-overlay-wire.md.
// Every message is a length word, then: u32 0 | u64 sequence | message | 32-byte MAC.

enum { MSG_ERROR = 0, MSG_AUTH = 2, MSG_DONT_HAVE = 3, MSG_GET_TX_SET = 6, MSG_TRANSACTION = 8, MSG_GET_QUORUM_SET = 9, MSG_QUORUM_SET = 10,
       MSG_SCP = 11, MSG_GET_SCP_STATE = 12, MSG_HELLO = 13, MSG_TX_SET = 17, MSG_DEMAND = 19, MSG_GRANT = 20 };
enum { OVERLAY_VERSION = 43, MESSAGE_MAX = 5 * 1024 * 1024, HANDSHAKE_MS = 5000, SEND_MS = 5000, FRAME_MS = 30000, PEERS_MAX = 3 }; // each peer needs 5 MB

typedef struct {
    int fd;
    u8 id[32], send_key[32], recv_key[32];
    u64 send_seq, recv_seq;
    const char *error;   // why the session ended, when it has
    char peer_said[101]; // the peer's own explanation, if it gave one
    u8 *in;              // the message now arriving, or the last one that did: its length word, then the rest
    usize have;          // how much of it is here
    u64 began;           // when its first byte came
} session;

static u8 inboxes[PEERS_MAX][4 + MESSAGE_MAX]; // one each, so a peer that stalls halfway through a message holds up only itself
static u8 outbox[TX_CAP + 64];

static void cert_hash(u8 out[32], const u8 network[32], u64 expiration, const u8 pub[32]) {
    u8 b[76];
    copy(b, network, 32);
    store32be(b + 32, 3);
    store64be(b + 36, expiration);
    copy(b + 44, pub, 32);
    sha256(out, b, 76);
}
static bool session_keys(session *s, const u8 secret[32], const u8 our_pub[32], const u8 their_pub[32], const u8 our_nonce[32], const u8 their_nonce[32]) {
    static const u8 none[32];
    u8 ikm[96], info[66], key[32];
    x25519(ikm, secret, their_pub);
    if (equal(ikm, none, 32)) return false;
    copy(ikm + 32, our_pub, 32);       // we dialed, so our key comes first
    copy(ikm + 64, their_pub, 32);
    hmac256(key, none, ikm, 96, null, 0);
    info[0] = 0; copy(info + 1, our_nonce, 32); copy(info + 33, their_nonce, 32); info[65] = 1;
    hmac256(s->send_key, key, info, 66, null, 0);
    info[0] = 1; copy(info + 1, their_nonce, 32); copy(info + 33, our_nonce, 32);
    hmac256(s->recv_key, key, info, 66, null, 0);
    wipe(ikm, sizeof ikm); wipe(key, sizeof key);
    return true;
}
static usize hello_write(u8 *out, usize cap, const keypair *node, const u8 network[32], const u8 our_pub[32], u64 expiration, const u8 nonce[32]) {
    static const u8 none[32];
    u8 h[32], sig[64];
    cert_hash(h, network, expiration, our_pub);
    ed25519_sign(sig, node, h, 32);
    writer w = {.p = out, .cap = cap};
    w_u32(&w, 0);                                         // length, filled in below
    w_u32(&w, 0); w_u64(&w, 0); w_u32(&w, MSG_HELLO);
    w_u32(&w, 30); w_u32(&w, OVERLAY_VERSION); w_u32(&w, OVERLAY_VERSION);
    w_raw(&w, network, 32);
    w_var(&w, "bare-stellar", 12);
    w_u32(&w, 11625);                                     // must be a valid port; nothing has to listen on it
    w_u32(&w, 0); w_raw(&w, node->pub, 32);
    w_raw(&w, our_pub, 32); w_u64(&w, expiration); w_var(&w, sig, 64);
    w_raw(&w, nonce, 32);
    w_raw(&w, none, 32);                                  // HELLO comes before there is a key to MAC it with
    store32be(out, 0x80000000u | (u32)(w.len - 4));
    return w.bad ? 0 : w.len;
}

static const char *fail(session *s, const char *why) {
    if (s->fd >= 0) sys_close(s->fd);
    s->fd = -1;
    return s->error = why;
}
static void frame_mac(u8 mac[32], const u8 key[32], const u8 *body, usize n) { hmac256(mac, key, body + 4, n - 36, null, 0); }

// Sends one message, given as the type and up to two pieces of body.
static bool overlay_send(session *s, u32 type, const void *a, usize an, const void *b, usize bn) {
    if (s->fd < 0) return false;
    writer w = {.p = outbox, .cap = sizeof outbox};
    w_u32(&w, 0); w_u32(&w, 0);
    w_u64(&w, s->send_seq++);
    w_u32(&w, type);
    w_raw(&w, a, an);
    if (bn) w_raw(&w, b, bn);
    if (w.bad || w.len + 32 > sizeof outbox) return false;
    u32 n = (u32)(w.len - 4 + 32);
    store32be(outbox, 0x80000000u | n);
    frame_mac(outbox + w.len, s->send_key, outbox + 4, n);
    if (!tcp_send(s->fd, outbox, 4 + n, now_ms() + SEND_MS)) { fail(s, "connection lost while sending"); return false; }
    return true;
}
static bool overlay_send_u32s(session *s, u32 type, u32 a, u32 b, int count) {
    u8 v[8];
    store32be(v, a); store32be(v + 4, b);
    return overlay_send(s, type, v, 4 * (usize)count, null, 0);
}

// Takes whatever has arrived, without waiting. True once a whole message is here; if the connection broke, s->fd is -1.
static bool receive(session *s) {
    for (;;) {
        usize want = 4;
        if (s->have >= 4) {
            u32 n = load32be(s->in) & 0x7fffffff;
            if (n < 48 || n > MESSAGE_MAX || n % 4) { fail(s, "peer sent an impossible length"); return false; }
            want += n;
            if (s->have == want) { s->have = 0; return true; }
        }
        i64 k = sys_read(s->fd, s->in + s->have, want - s->have);
        if (k == 0) fail(s, "peer closed the connection");
        else if (k < 0 && sys_socket_error(s->fd) != 0) fail(s, "connection lost");
        if (k <= 0) return false;
        if (!s->have) s->began = now_ms();
        s->have += (usize)k;
    }
}
// Checks the message that just arrived. It ends up in *m, positioned after its type.
static const char *open_message(session *s, reader *m, u32 *type) {
    u8 mac[32];
    const u8 *inbox = s->in + 4;
    u32 n = load32be(s->in) & 0x7fffffff;
    *type = load32be(inbox + 12);
    *m = r_over(inbox + 16, n - 48);
    if (load32be(inbox) != 0) return fail(s, "peer sent an unknown message version");
    if (*type == MSG_ERROR) {                             // never MACed, so look before checking
        u32 len;
        r_u32(m);
        const u8 *text = r_var(m, &len, 100);
        for (u32 i = 0; text && i < len; i++) s->peer_said[i] = text[i] >= 32 && text[i] < 127 ? (char)text[i] : '?';
        return fail(s, "peer refused us");
    }
    if (*type == MSG_HELLO && s->recv_seq == 0) return null; // comes before there are keys, and only then
    frame_mac(mac, s->recv_key, inbox, n);
    if (load64be(inbox + 4) != s->recv_seq++ || !equal(mac, inbox + n - 32, 32)) return fail(s, "message failed authentication");
    return null;
}

static const char *next_message(session *s, reader *m, u32 *type, u64 deadline) { // for the handshake, when there is only one peer to wait for
    do if (s->fd < 0 || !wait_for(s->fd, SYS_POLLIN, deadline)) return s->fd < 0 ? s->error : fail(s, "handshake timed out");
    while (!receive(s));
    return open_message(s, m, type);
}

// Returns null on success. s->in must be set. peer is the key we insist on talking to; without it an impostor could sit in between.
static const char *overlay_connect(session *s, const u8 ip[4], u16 port, const keypair *node, const u8 network[32], const u8 peer[32]) {
    u8 secret[32], pub[32], nonce[32], hello[512], h[32];
    reader m;
    u32 type, len;
    *s = (session){.fd = -1, .in = s->in};
    if (!sys_random(secret, 32) || !sys_random(nonce, 32)) return fail(s, "no randomness");
    x25519_public(pub, secret);
    usize n = hello_write(hello, sizeof hello, node, network, pub, now_seconds() + 3600, nonce);
    u64 deadline = now_ms() + HANDSHAKE_MS;
    s->fd = tcp_connect(ip, port, deadline);
    if (s->fd < 0) return fail(s, "could not connect");
    if (!tcp_send(s->fd, hello, n, deadline)) return fail(s, "connection lost while sending hello");
    if (next_message(s, &m, &type, deadline)) return s->error;
    if (type != MSG_HELLO) return fail(s, "expected hello");

    r_u32(&m); r_u32(&m); r_u32(&m);
    const u8 *their_network = r_hash(&m);
    r_var(&m, &len, 100);
    r_u32(&m); r_u32(&m);
    const u8 *id = r_hash(&m), *their_pub = r_hash(&m);
    u64 expiration = r_u64(&m);
    const u8 *sig = r_var(&m, &len, 64), *their_nonce = r_hash(&m);
    if (m.bad || len != 64) return fail(s, "malformed hello");
    if (!equal(their_network, network, 32)) return fail(s, "peer is on another network");
    if (!equal(id, peer, 32)) return fail(s, "peer is not who we expected");
    cert_hash(h, network, expiration, their_pub);
    if (expiration < now_seconds() || !ed25519_verify(sig, id, h, 32)) return fail(s, "peer's certificate is not valid");
    copy(s->id, id, 32);
    if (!session_keys(s, secret, pub, their_pub, nonce, their_nonce)) return fail(s, "bad session key");
    wipe(secret, sizeof secret);

    overlay_send_u32s(s, MSG_AUTH, 200, 0, 1);            // 200: flow control in bytes, which is mandatory
    overlay_send_u32s(s, MSG_GRANT, 0xffffffff, 0xffffffff, 2); // the peer may send freely; TCP still pushes back
    for (;;) {                                            // the peer's first grant is the proof that it kept us
        if (next_message(s, &m, &type, deadline)) return s->error;
        if (type == MSG_GRANT) return null;
    }
}

// The next message worth looking at from any session. Returns the session, or null when the deadline passes
// or every session is gone. Pings are answered here.
static session *overlay_next(session *ss, int count, reader *m, u32 *type, u64 deadline) {
    static int turn;
    for (;;) {
        sys_pollfd p[PEERS_MAX];
        int open = 0;
        u64 now = now_ms();
        for (int i = 0; i < count; i++) {
            if (ss[i].fd >= 0 && ss[i].have && now > ss[i].began + FRAME_MS) fail(&ss[i], "peer stalled inside a message");
            p[i] = (sys_pollfd){ss[i].fd, SYS_POLLIN, 0}; open += ss[i].fd >= 0; // poll skips -1
        }
        if (!open || now >= deadline) return null;
        if (sys_poll(p, (u32)count, (int)(deadline - now)) <= 0) continue;
        for (int k = 0; k < count; k++) {
            int i = (turn + k) % count;
            session *s = &ss[i];
            if (s->fd < 0 || !p[i].revents) continue;
            if (!receive(s)) continue;
            turn = i + 1;
            if (open_message(s, m, type)) break;
            if (*type == MSG_GET_QUORUM_SET) {
                u8 want[4], hash[32];
                store32be(want, MSG_QUORUM_SET);
                copy(hash, r_hash(m), 32);
                overlay_send(s, MSG_DONT_HAVE, want, 4, hash, 32);
                break;
            }
            return s;
        }
    }
}
