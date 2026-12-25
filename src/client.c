// Submitting a transaction and proving where it landed, using nothing but validators' own peer-to-peer messages.

#ifndef LOST_MS
#define LOST_MS 30000        // no ledger for this long means consensus is out of sight. Tests shorten all three
#define PATIENCE_MS 2000     // how long one peer may take to send a transaction set before another is asked
#define LIVE_MS 2000         // a ledger that comes so long after the one before it has just closed. Old ones come all at once
#endif

typedef struct { u64 ledger; i64 seq; u8 request[32], hash[32]; u32 delivers; } own_tx; // delivers: how often the permission asked about is in it

typedef struct {
    const network *net;
    keypair node;          // a throwaway identity for this connection; it has nothing to do with any account
    session peer[PEERS_MAX];
    observer seen;
    ledger_value recent[64];
    u32 supplier;          // the peer that last sent a transaction set we asked for
    u64 made;              // the newest ledger when the transaction now being sent was prepared
    int owns; own_tx own[WINDOW]; // what one account did in the ledgers up to then
    u64 elsewhere;         // the last of those in which somebody else delivered the permission, or 0
} client;

typedef struct {
    u64 ledger;            // where it was included
    u8 header_hash[32];    // SHA-256 of that ledger's header, vouched for by the next ledger: the anchor for checking results
    u64 accepted_ms, included_ms;
    u32 sends;                    // how often it had to be offered before a validator took it
    u32 ledgers;                  // how many closed without it
    i64 seq;                      // the number it was included with
    bool dead, overtaken;         // it was not included and never can be; because its sequence number was taken
    u64 elsewhere;                // where somebody else delivered the permission that is in it, or 0
} receipt;

static int client_open(client *c, const network *net) { // number of validators connected
    u8 seed[32], ip[4];
    int open = 0;
    zero(c, sizeof *c);
    c->net = net;
    observer_init(&c->seen, net);
    if (!sys_random(seed, 32)) die("no randomness");
    keypair_from_seed(&c->node, seed);
    for (u32 i = 0; i < net->count; i++) {
        c->peer[i].fd = -1;
        c->peer[i].in = inboxes[i];
        if (!resolve(ip, net->v[i].host)) c->peer[i].error = "could not resolve host";
        else for (int attempt = 0; attempt < 2; attempt++)
            if (!overlay_connect(&c->peer[i], ip, net->port, &c->node, c->seen.id, net->v[i].id)) { open++; break; }
    }
    return open;
}

static const ledger_value *final_value(const client *c, u64 slot) {
    return is_final(&c->seen, slot) ? &c->recent[slot % countof(c->recent)] : null;
}
// Handles one message. SCP is absorbed into c->seen; *type tells the caller what arrived. False on timeout or when nobody is left.
static bool client_step(client *c, session **from, reader *m, u32 *type, u64 deadline) {
    *from = overlay_next(c->peer, (int)c->net->count, m, type, deadline);
    if (!*from) return false;
    if (*type == MSG_SCP) {
        ledger_value v;
        if (observe(&c->seen, *m, now_seconds(), &v)) c->recent[v.slot % countof(c->recent)] = v;
    }
    return true;
}
static void broadcast(client *c, u32 type, const void *a, usize an, const void *b, usize bn) {
    for (u32 i = 0; i < c->net->count; i++) overlay_send(&c->peer[i], type, a, an, b, bn);
}
// Catches up to the newest closed ledger. Peers replay about a minute of history, oldest first. A ledger comes every 5 seconds, so after an older
// one there is a newer one already, or in a moment. Without it, a transaction of this account could be overlooked, and its number used again.
static bool client_sync(client *c, u64 deadline) {
    session *from; reader m; u32 type;
    for (u32 i = 0, sent = 0; i < c->net->count && !sent; i++) sent = overlay_send_u32s(&c->peer[i], MSG_GET_SCP_STATE, 0, 0, 1);
    for (u64 last = 0, came = 0; ; ) {
        const ledger_value *v = final_value(c, c->seen.latest);
        if (v && v->close_time + 5 >= now_seconds()) return true;
        if (v && v->slot > last) {                             // if our clock is fast, none ever is that new
            if (last && now_ms() > came + LIVE_MS) return true;
            last = v->slot; came = now_ms();
        }
        if (!client_step(c, &from, &m, &type, deadline)) return false; // an old ledger is no use: everything built on it would be stale
    }
}
// Fetches the transaction set of a final ledger and checks its hash. It stays readable until the next message is read.
// Asks one validator at a time, starting with the last one that delivered, and moves on when it has nothing, sends
// something else or takes too long. A late answer from any of them still counts.
static bool fetch_set(client *c, const ledger_value *v, reader *set, u64 deadline) {
    u8 want[32], h[32];
    copy(want, v->tx_set, 32);
    for (u32 i = 0, first = c->supplier; i < 2 * c->net->count && now_ms() < deadline; i++) {
        session *asked = &c->peer[(first + i) % c->net->count], *from;
        reader m; u32 type;
        u64 patience = now_ms() + PATIENCE_MS;
        if (!overlay_send(asked, MSG_GET_TX_SET, want, 32, null, 0)) continue;
        while (client_step(c, &from, &m, &type, patience < deadline ? patience : deadline)) {
            if (type == MSG_TX_SET) {
                sha256(h, m.p, r_left(&m));
                if (equal(h, want, 32)) { *set = m; c->supplier = (u32)(from - c->peer); return true; }
            }
            if (from == asked && (type == MSG_TX_SET || type == MSG_DONT_HAVE)) break;
        }
    }
    return false;
}
static bool wait_final(client *c, u64 slot, u64 deadline) {
    session *from; reader m; u32 type;
    u64 asked = 0;
    while (!final_value(c, slot)) {
        if (c->seen.latest > slot && now_ms() > asked + 3000) { broadcast(c, MSG_GET_SCP_STATE, (u8[4]){(u8)(slot >> 24), (u8)(slot >> 16), (u8)(slot >> 8), (u8)slot}, 4, null, 0); asked = now_ms(); }
        u64 step = now_ms() + 1000;
        if (!client_step(c, &from, &m, &type, step < deadline ? step : deadline) && now_ms() >= deadline) return false;
        bool any = false;
        for (u32 i = 0; i < c->net->count; i++) any |= c->peer[i].fd >= 0;
        if (!any) return false;
    }
    return true;
}

// ---- picking the sequence number -------------------------------------------------------------------------------------

// What a transaction asks for: its operations, and for one that extends or restores entries, which. Not its number, its window and its signature, nor what a
// contract call declares about itself, which follows from the call and can be more the next time.
static void request_hash(u8 out[32], reader e) {
    sha256_ctx s;
    sha256_init(&s);
    walk(&e, "iMilUN");
    const reader ops = e;
    walk(&e, "*q");
    const u32 op = r_left(&ops) < 12 ? 0 : load32be(ops.p + 8);  // the first one, if it is as tx_begin writes it
    if (op == OP_EXTEND || op == OP_RESTORE) walk(&e, "ir*L*L");
    if (!e.bad) sha256_update(&s, ops.p, (usize)(e.p - ops.p));
    sha256_final(&s, out);
}
static presence find_own(reader set, const u8 account[32], reader *e) {
    u8 start[40] = {0, 0, 0, 2};                          // an ordinary transaction from an ordinary account
    copy(start + 8, account, 32);
    return find(set, "W", 'T', start, sizeof start, e);
}
// How often a permission is delivered in there, by anybody. The network takes the same signature in two forms.
static u32 deliveries(reader whole, const char *shape, const permission *by, u32 max_ledger) {
    u32 n = 0;
    for (u8 form = 2; by && form <= 3; form++) {
        u8 start[48] = {0, 0, 0, form, 0, 0, 0, 1};       // from a contract, which is the wallet; its number
        copy(start + 8, by->wallet, 32); store64be(start + 40, permission_number(by, max_ledger));
        n += count(whole, shape, 'C', start, sizeof start);
    }
    return n;
}
static u32 window_end(u64 slot) { return (u32)(slot / WINDOW * WINDOW + WINDOW); } // the first ledger after the window that this one is in
static const char *note_own(client *c, const tx_params *p, u64 slot, reader set) {
    reader e;
    presence found = find_own(set, p->source, &e);
    if (found == UNREADABLE) return "a transaction set has a form this program does not know";
    u32 all = deliveries(set, "W", p->by, window_end(slot)), ours = found == PRESENT ? deliveries(e, "T", p->by, window_end(slot)) : 0;
    if (all > ours) c->elsewhere = slot;
    if (found == ABSENT) return null;
    own_tx *o = &c->own[c->owns++];
    o->delivers = ours;
    sha256_ctx s;
    o->ledger = slot;
    o->seq = (i64)load64be(e.p + 44);
    request_hash(o->request, e);
    // Its transaction hash, if it has one signature like ours.
    sha256_init(&s); sha256_update(&s, c->seen.id, 32); sha256_update(&s, e.p, r_left(&e) < 76 ? 0 : r_left(&e) - 76); sha256_final(&s, o->hash);
    return null;
}
// Reads the last WINDOW ledgers for transactions of this account. Asks for all of them at once, spread over the peers,
// which saves the waiting. Whatever has not come once they fall silent is fetched one by one.
static const char *read_own(client *c, const tx_params *p) {
    session *from; reader m; u32 type, missing = 0, awaited = 0, turn = 0;
    const char *problem = null;
    u8 h[32];
    u64 first = c->made - WINDOW + 1;
    c->owns = 0; c->elsewhere = 0;
    for (u64 slot = first; slot <= c->made; slot++) {
        if (!wait_final(c, slot, now_ms() + LOST_MS)) return "lost sight of consensus";
        if (!final_value(c, slot)->empty) missing |= 1u << (slot - first);
    }
    for (u64 slot = first; slot <= c->made; slot++) {
        if (!(missing >> (slot - first) & 1)) continue;
        for (u32 tries = 0; tries < c->net->count; tries++) if (overlay_send(&c->peer[turn++ % c->net->count], MSG_GET_TX_SET, final_value(c, slot)->tx_set, 32, null, 0)) { awaited++; break; }
    }
    for (u64 silence = now_ms() + PATIENCE_MS / 2; awaited && !problem && client_step(c, &from, &m, &type, silence); ) {
        if (type != MSG_TX_SET && type != MSG_DONT_HAVE) continue;
        awaited--;
        silence = now_ms() + PATIENCE_MS / 2;
        if (type != MSG_TX_SET) continue;
        sha256(h, m.p, r_left(&m));
        for (u64 slot = first; slot <= c->made; slot++)
            if (missing >> (slot - first) & 1 && equal(h, final_value(c, slot)->tx_set, 32)) {
                problem = note_own(c, p, slot, m);
                missing &= ~(1u << (slot - first));
                c->supplier = (u32)(from - c->peer);
                break;
            }
    }
    for (u64 slot = first; slot <= c->made && !problem; slot++) {
        if (!(missing >> (slot - first) & 1)) continue;
        ledger_value v = *final_value(c, slot);
        problem = fetch_set(c, &v, &m, now_ms() + 20000) ? note_own(c, p, slot, m) : "could not fetch a transaction set";
    }
    return problem;
}
// Picks the sequence number and the last ledger for the next transaction, from the ledger alone. Nothing is stored.
//
// The rule: of all attempts that could still be applied, at most one can be. Ledgers are divided into windows of 8, and
// a transaction is valid only in the window it was made for. The number is the window's own, or one above the highest
// this account used in the window. So:
// - The same command again, while the first try is still open, sees the same ledgers and picks the same number. Only one
//   transaction can use it.
// - Once anything uses that number or a higher one, the first try is dead, and the next number is new.
// - Once the window is over, everything made for it is dead or done.
// The window's number is above what any account created before the window's last ledger starts with, (ledger << 32), and
// above what counting up from there reaches.
static void pick(tx_params *p, u64 made, const own_tx *own, int owns) {
    p->max_ledger = window_end(made + 1);
    p->seq = (i64)(((u64)p->max_ledger - 1) << 32) + 1;
    for (int i = 0; i < owns; i++) if (own[i].seq >= p->seq) p->seq = own[i].seq + 1;
}
static const char *prepare(client *c, tx_params *p) {
    if (!client_sync(c, now_ms() + 15000)) return "could not see a recent ledger (is this computer's clock right?)";
    c->made = c->seen.latest;
    const char *problem = read_own(c, p);
    if (!problem) pick(p, c->made, c->own, c->owns);
    return problem;
}
// The newest transaction in those ledgers, but after `since`, that asked for exactly the same as this one, or null.
static const own_tx *same_request(const client *c, const transaction *t, const permission *by, u64 since) {
    u8 h[32]; const own_tx *found = null;
    request_hash(h, r_over(tx_envelope(t), tx_size(t)));
    for (const own_tx *o = c->own; o < c->own + c->owns; o++) if (o->ledger > since && (by ? o->delivers != 0 : equal(o->request, h, 32))) { found = o; since = o->ledger; }
    return found;
}

// ---- sending ---------------------------------------------------------------------------------------------------------

// Looks for the transaction in one final ledger. Sets r->ledger if it is there and r->dead if it now never can be.
static const char *look(client *c, const transaction *t, const tx_params *p, u64 slot, receipt *r) {
    if (!wait_final(c, slot, now_ms() + LOST_MS)) return "lost sight of consensus, so the transaction may still be included";
    ledger_value v = *final_value(c, slot);
    reader set;
    if (!v.empty) {
        if (!fetch_set(c, &v, &set, now_ms() + 20000)) return "could not fetch a transaction set, and the transaction may be in it";
        presence ours = find(set, "W", 'T', tx_envelope(t), tx_size(t), null); // also finds it inside someone's fee bump
        if (ours == UNREADABLE) return "a transaction set has a form this program does not know, and the transaction may be in it";
        reader e;
        bool other = ours == ABSENT && find_own(set, tx_envelope(t) + 8, &e) == PRESENT;
        u32 mine = other ? deliveries(e, "T", p->by, p->max_ledger) : ours == PRESENT; // an earlier try of ours can have the same permission
        if (deliveries(set, "W", p->by, p->max_ledger) > mine) r->elsewhere = slot;
        if (ours == PRESENT) { r->ledger = slot; return null; }
        // If another transaction of this account used our number or a higher one, ours is dead already. A permission in it is not, unless that was it.
        if (other && load64be(e.p + 44) >= load64be(tx_envelope(t) + 44)) { r->overtaken = true; r->dead = !p->by || mine; }
    }
    r->dead |= p->max_ledger && slot + 1 >= p->max_ledger;
    r->ledgers++;
    return null;
}
// Offers a prepared transaction until it is included or its window is over. Null once it is included, otherwise what
// went wrong. When neither r->ledger nor r->dead is set at the end, its fate is still open.
static const char *submit(client *c, const transaction *t, const tx_params *p, receipt *r) {
    session *from; reader m; u32 type;
    u8 full_hash[32], demand[36];
    const char *problem = null;
    zero(r, sizeof *r);
    if (t->w.bad) { r->dead = true; return "the transaction could not be built"; }
    u64 start = now_ms(), slot = c->made + 1;
    sha256(full_hash, tx_envelope(t), tx_size(t));   // peers index by the hash of the signed envelope, not by the transaction hash
    store32be(demand, 1);
    copy(demand + 4, full_hash, 32);
    // A peer hands a transaction back on demand only once its queue has accepted it, and stays silent otherwise, so ask
    // until it answers. The first ledgers to arrive can be ones that closed before we sent: peers were still replaying
    // them when client_sync was satisfied. Those say nothing about us, so only a ledger after them ends the wait.
    u64 old = c->seen.latest + 1;
    u32 asks = 0;
    for (u64 ask = start; !r->accepted_ms && now_ms() < start + 3000 && !final_value(c, old + 1); ) {
        if (now_ms() < start + 500 && c->seen.latest > old) old = c->seen.latest;
        if (now_ms() >= ask) {
            if (!(asks++ & 1)) { broadcast(c, MSG_TRANSACTION, tx_envelope(t), tx_size(t), null, 0); r->sends++; }
            broadcast(c, MSG_DEMAND, demand, 36, null, 0);
            ask = now_ms() + 300;
        }
        if (client_step(c, &from, &m, &type, ask) && type == MSG_TRANSACTION && r_left(&m) == tx_size(t) && equal(m.p, tx_envelope(t), tx_size(t)))
            r->accepted_ms = now_ms() - start;
    }
    for (; !problem && !r->ledger && !r->dead; slot++) {
        problem = look(c, t, p, slot, r);
        if (!p->max_ledger && r->ledgers == 12) problem = "not included in 12 ledgers; it has no last ledger, so it still could be";
        if (!problem && !r->ledger && !r->dead && !r->accepted_ms) { broadcast(c, MSG_TRANSACTION, tx_envelope(t), tx_size(t), null, 0); r->sends++; }
    }
    r->included_ms = now_ms() - start;
    if (!r->dead) return problem;
    if (r->overtaken) return "another transaction of this account used that sequence number";
    return r->accepted_ms ? "a validator accepted it, but it was not included in its window" : "no validator accepted it (they do not say why)";
}

// Included is not the end of it for a permission that is good by itself: if the transaction failed, somebody else can still
// deliver what is in it until the window is over. So look until then. False if that could not be seen.
static bool outlast(client *c, const permission *by, receipt *r) {
    reader set;
    for (u64 slot = r->ledger + 1; slot < window_end(r->ledger) && !r->elsewhere; slot++) {
        if (!wait_final(c, slot, now_ms() + LOST_MS)) return false;
        ledger_value v = *final_value(c, slot);
        if (v.empty) continue;
        if (!fetch_set(c, &v, &set, now_ms() + 20000)) return false;
        if (deliveries(set, "W", by, window_end(slot))) r->elsewhere = slot;
        else if (find(set, "W", 'T', null, 0, null) == UNREADABLE) return false;
    }
    return true;
}

// The next ledger's transaction set names the hash of this ledger's header, and that header commits to our result.
// Costs one more ledger of waiting, and is only needed to prove the outcome later.
static bool anchor(client *c, receipt *r) {
    if (!wait_final(c, r->ledger + 1, now_ms() + LOST_MS)) return false;
    ledger_value next = *final_value(c, r->ledger + 1);
    reader set;
    if (next.empty) copy(r->header_hash, next.previous, 32);
    else if (fetch_set(c, &next, &set, now_ms() + 20000) && r_u32(&set) == 1) copy(r->header_hash, r_hash(&set), 32);
    else return false;
    return true;
}
