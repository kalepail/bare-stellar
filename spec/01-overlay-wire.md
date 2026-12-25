# 01. Overlay wire protocol: connect, handshake, stay connected

Scope: everything a client needs to open TCP to a stellar-core node as the initiator, complete the handshake, and keep the connection. You should not need to open the C++.

## 0. Conventions and provenance

- We are **A**, the initiator (`WE_CALLED_REMOTE`). The validator is **B** (`REMOTE_CALLED_US`).
- All integers are **big-endian**. All encodings are XDR (RFC 4506): every field is a multiple of 4 bytes, and variable opaque/string is `u32 length`, bytes, then 0-3 zero pad bytes. Non-zero padding is rejected (`xdrpp/xdrpp/marshal.cc:51-55`).
- `||` is byte concatenation. `HMAC(key, data)` is HMAC-SHA256. `SHA256(x)` is one pass.
- Tags:
  - **REQUIRED**: B enforces it. Get it wrong and the connection fails.
  - **CONVENTION**: stellar-core does it, B does not check.
  - **B DOES**: behavior of B that you must be ready for.
  - **LIVE**: observed on testnet on 2026-12-23.
- Citations are relative to `reference/`. `core/` means `stellar-core/src/` at tag v30.0.0 (commit 0e49751). `x/` means `core/protocol-curr/xdr/`.

### v30.0.0, master, and the 30.1.0 that testnet runs

| Item | v30.0.0 | master c4e35bf | testnet, LIVE |
|---|---|---|---|
| Overlay XDR | stellar-xdr 4f524bb | same submodule commit | compatible |
| `OVERLAY_PROTOCOL_VERSION` | 43 (`core/main/Config.cpp:166`) | 43 | 43 |
| `OVERLAY_PROTOCOL_MIN_VERSION` | **42** (`core/main/Config.cpp:165`) | **43** | **43** |
| `core/overlay/*` other than tests | baseline | only ledger-snapshot plumbing and test-only hooks in `Peer`, `TCPPeer`, `OverlayManager` differ | n/a |

All three testnet validators report `stellar-core 30.1.0 (2b586085c05cb4b8624c044ae3207d4a90245c1d)`. That commit is not public. **Testnet's minimum overlay version is 43, not the 42 in the v30.0.0 source.** A client that advertises 42 is rejected (LIVE: `ERR_CONF "wrong protocol version"`).

Everything else in this document that was exercised live behaved as v30.0.0 reads. What could still differ in 30.1.0 without being visible: SDF's config values (timeouts, connection limits) and flow-control timer details.

## 1. Framing

### 1.1 Record mark (REQUIRED)

| Offset | Size | Meaning |
|---|---|---|
| 0 | 4 | big-endian `0x80000000 \| N`, where N is the body length in bytes |
| 4 | N | body: one XDR `AuthenticatedMessage` |

- Sending: core always sets bit 31 (`xdrpp/xdrpp/marshal.cc:28-29`). Setting it is CONVENTION: B masks it off (`core/overlay/TCPPeer.cpp:703-710`), and LIVE a client that never set it worked.
- Receiving: **mask with `0x7fffffff`**. B always sets the bit, so the raw word looks like a 2 GB length.
- There are no continuation fragments. One record is one message.
- N excludes the 4-byte mark. N must be a multiple of 4 and the XDR must consume it exactly (`xdrpp/xdrpp/marshal.h:158-160, 207-210`; `core/overlay/TCPPeer.cpp:816-821`). Violation: `ERR_DATA "received corrupt XDR"`. REQUIRED.

### 1.2 Size limits B enforces on what we send (REQUIRED)

`core/overlay/TCPPeer.cpp:697-728`. Violation is a silent drop (no ERROR_MSG).

| State of B | Limit on N |
|---|---|
| any | N > 0 |
| before B has processed our AUTH | N <= 4096 (`0x1000`, `core/overlay/TCPPeer.h:19`) |
| after | N <= 5,242,880 if the last closed ledger's protocol is >= 29, else 16,777,216 (`core/overlay/Peer.h:26-27`, `TCPPeer.cpp:691-694`) |

### 1.3 What size can B send us

| Source | Max body N | Bounded by |
|---|---|---|
| HELLO | 376 | versionStr max 100 bytes |
| ERROR_MSG | 156 | msg max 100 bytes |
| PEERS | 852 as sent (50 IPv4 entries); XDR max 2852 | `core/overlay/Peer.cpp:703` |
| flood messages (section 5) | 44 + our outstanding byte grant | B cannot send a flood message larger than the byte credit we gave it |
| survey messages (21-24) | 64,204 | `EncryptedBody<64000>`. **Not** flow-controlled, relayed to every peer, can arrive unsolicited |
| TX_SET, GENERALIZED_TX_SET, SCP_QUORUMSET | up to the 5 MiB limit | only sent in reply to our request |

A fixed receive buffer therefore needs 64,204 bytes or more, and more than 44 + the byte grant for flood messages. The MAC is the last 32 bytes and covers a contiguous prefix, so a message you do not care about can be HMACed as a stream and discarded without buffering.

### 1.4 AuthenticatedMessage

`x/Stellar-overlay.x:352-361`. One layout for every message:

| Offset in body | Size | Field | Value |
|---|---|---|---|
| 0 | 4 | union discriminant `v` | 0 (REQUIRED; anything else is corrupt XDR) |
| 4 | 8 | `sequence` | u64 |
| 12 | N-44 | `StellarMessage` | starts with the u32 `MessageType` |
| N-32 | 32 | `mac` | fixed 32 bytes, no length prefix |

| Message | sequence | mac | Consumes a sequence number |
|---|---|---|---|
| HELLO | 0 | 32 zero bytes | no |
| ERROR_MSG, at any time | 0 | 32 zero bytes | **no** |
| everything else | per-direction counter | `HMAC(K_dir, body[4 .. N-32))` | yes, +1 |

(`core/overlay/Hmac.cpp:64-80` send, `36-62` receive; `core/overlay/Peer.cpp:1052-1070`.)

- **MACed bytes: `u64 sequence || StellarMessage`.** The record mark and `v` are not covered.
- Each direction has its own counter, starting at 0. AUTH is sequence 0 in both directions; HELLO does not count.
- B requires the exact next sequence (no gaps, no reordering) and a valid MAC. Failure: `ERR_AUTH "unexpected auth sequence"` or `"unexpected MAC"`, then drop. REQUIRED.
- For HELLO and ERROR_MSG B ignores `sequence` and `mac` completely, so zeros are CONVENTION.
- **Receive rule: test for type 0 (ERROR_MSG) before checking sequence and MAC.** Every ERROR_MSG carries sequence 0 and a zero MAC, also after authentication (LIVE). A client that verifies first reports "bad sequence" and hides the reason it was dropped. The `stellar-overlay` Rust crate has this bug (`stellar-overlay/src/session.rs:180-204`).

## 2. HELLO

### 2.1 Layout

`x/Stellar-overlay.x:36-54`, `x/Stellar-types.x:55-59, 82, 96-99`. L = version string length, P = L rounded up to a multiple of 4. Offsets are in the body (after the record mark).

| Offset | Size | Field | What to send | Status |
|---|---|---|---|---|
| 0 | 4 | v | 0 | REQUIRED |
| 4 | 8 | sequence | 0 | ignored |
| 12 | 4 | MessageType HELLO | 13 | REQUIRED |
| 16 | 4 | ledgerVersion | anything (0 works LIVE) | junk allowed |
| 20 | 4 | overlayVersion | 43 | REQUIRED >= B's min (43) |
| 24 | 4 | overlayMinVersion | 43 (0 works LIVE) | REQUIRED <= overlayVersion and <= B's version (43) |
| 28 | 32 | networkID | `SHA256(passphrase)` | REQUIRED exact |
| 60 | 4 | versionStr length L | 0..100 | REQUIRED <= 100 |
| 64 | P | versionStr bytes + zero pad | anything (empty works LIVE) | junk allowed |
| 64+P | 4 | listeningPort (int32) | 1..65535 | REQUIRED range; need not be open |
| 68+P | 4 | peerID key type | 0 (ED25519) | REQUIRED |
| 72+P | 32 | peerID | our Ed25519 public key | REQUIRED, matches cert signature |
| 104+P | 32 | cert.pubkey | our X25519 public key | REQUIRED |
| 136+P | 8 | cert.expiration | u64 unix seconds | REQUIRED >= B's clock |
| 144+P | 4 | cert.sig length | 64 | REQUIRED |
| 148+P | 64 | cert.sig | Ed25519 signature | REQUIRED |
| 212+P | 32 | nonce | 32 random bytes | any value accepted |
| 244+P | 32 | mac | zero | ignored |
| 276+P | | end; N = 276 + P | | |

Testnet networkID = `SHA256("Test SDF Network ; September 2015")` = `cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd472`. Both spaces around the semicolon are part of the string.

### 2.2 AuthCert

`core/overlay/PeerAuth.cpp:21-34, 55-69`.

```
preimage (76 bytes) = networkID[32] || u32 3 || u64 expiration || cert.pubkey[32]
h                   = SHA256(preimage)                      // 3 = ENVELOPE_TYPE_AUTH
cert.sig            = Ed25519_sign(node_seed, h)            // message is the 32-byte hash h
```

This is plain Ed25519 with the 32-byte digest as the message (not Ed25519ph).

- REQUIRED: `expiration >= B's unix time`. That is the only expiry rule (`PeerAuth.cpp:58`).
- **There is no upper bound.** `0xffffffffffffffff` is accepted (LIVE, 330 s session). A client with no clock can send that, and a client with a fixed X25519 key can hardcode one precomputed signature and never run Ed25519 at all.
- CONVENTION: core uses now + 3600 and reissues when less than 1800 s remain.
- CONVENTION (your security): verify B's cert the same way, with B's `peerID`. Without that check, the MAC keys prove nothing about who B is. Known testnet peerIDs, all confirmed LIVE, from `stellar-core/docs/stellar-core_testnet.cfg`:

| Host (port 11625) | peerID |
|---|---|
| core-testnet1.stellar.org | `d57269d96250f7496d079be2e8351236efffe8d39c2e06bfabb1421f17fc671c` |
| core-testnet2.stellar.org | `a824cd18bc9d75064d299a5b5baca43bc3aa2f326938153d8c2f9bb5cb6df033` |
| core-testnet3.stellar.org | `b55d10b2bb7d284ed5c03a47a5e1b590c90f578355471cc4507bbe8204d23c8b` |

### 2.3 What B checks, in order

`core/overlay/Peer.cpp:1832-1970`. "Silent" means no ERROR_MSG, only a FIN about 5 s later (section 6.4).

| # | Check | On failure | HELLO reply already sent? |
|---|---|---|---|
| 0 | Frame size, XDR decodes, no trailing bytes | size: silent. XDR: `ERR_DATA "received corrupt XDR"` | no |
| 1 | No HELLO received before on this connection | silent (or `ERR_AUTH`, since a second HELLO is MAC-checked) | n/a |
| 2 | cert.expiration >= now, then cert.sig valid under **B's** networkID | **silent** | no |
| 3 | peerID not in B's ban table | silent | no |
| 4 | ECDH and key derivation; an all-zero shared secret is refused | silent | no |
| | **B sends its HELLO here** (line 1893) | | |
| 5 | `min <= version`, `version >= B.min`, `min <= B.version` | `ERR_CONF "wrong protocol version"` | yes |
| 6 | peerID is not B's own | `ERR_CONF "connecting to self"` | yes |
| 7 | networkID equal | `ERR_CONF "wrong network passphrase"` | yes |
| 8 | 1 <= listeningPort <= 65535 | `ERR_CONF "bad address"` | yes |
| 9 | peerID not already connected (pending or authenticated, either direction) | `ERR_CONF "already-connected peer: XXXXX"` | yes |

Consequences:

- **Wrong passphrase, wrong cert hash, bad signature and expired cert all look the same: no bytes at all, then FIN after 5 s** (LIVE for wrong passphrase and for expired). Row 7 is only reachable if the HELLO field and the cert disagree.
- For rows 5-9 B's HELLO arrives first and the ERROR_MSG follows, so your AUTH may cross it on the wire.
- Row 9 (LIVE: `"already-connected peer: GBGFE"`): use a fresh node key per process, or expect this rejection while an old connection is still up.
- When every check passes B sends nothing after its HELLO. It waits for our AUTH.
- B stores our source IP with `listeningPort` in its peer database, may gossip it in PEERS to others, and may dial it back (`Peer.cpp:1934`, `PeerManager.cpp:211-232`, `OverlayManagerImpl.cpp:790-794`). Harmless when nothing listens there.
- The three comparisons in row 5 are the only use B makes of the versions. `overlayVersion = 0xffffffff, overlayMinVersion = 0` passes them for any B and worked LIVE. Useful as a fallback when testnet raises its minimum; 43/43 is the honest default.

### 2.4 B's HELLO to us

Same layout. LIVE: P = 64, N = 340, mark `80000154`, expiration 1800-3600 s ahead. You need `cert.pubkey` and `nonce` from it. P varies with the version string, so parse the length; do not hardcode offsets.

## 3. Keys

`core/crypto/Curve25519.cpp:50-75`, `core/crypto/SHA.cpp:107-130`, `core/overlay/PeerAuth.cpp:71-137`. As initiator:

```
a, A    = our X25519 secret, public      (A is cert.pubkey in our HELLO)
B       = cert.pubkey from B's HELLO
nA, nB  = HELLO nonce of ours, of B

q       = X25519(a, B)                                      // standard RFC 7748 clamping
K       = HMAC(key = 32 zero bytes, q || A || B)            // extract: 96 bytes, initiator's key first
K_send  = HMAC(K, 0x00 || nA || nB || 0x01)                 // expand: 66 bytes. We send, B verifies
K_recv  = HMAC(K, 0x01 || nB || nA || 0x01)                 // expand: 66 bytes. B sends, we verify
```

REQUIRED, all of it. Points people get wrong:

- The first byte is the role byte (0 for initiator-to-responder, 1 for the reverse). The last byte `0x01` is the HKDF-expand counter. Both are single bytes, not XDR words.
- The nonce order **swaps** in `K_recv`: the sender's nonce always comes first.
- The public-key order in the extract step does not swap. It is always initiator, responder.
- There is no info string and no salt beyond the 32 zero bytes.

## 4. AUTH and the end of the handshake

### 4.1 AUTH message

N = 52:

| Offset | Size | Field | Value |
|---|---|---|---|
| 0 | 4 | v | 0 |
| 4 | 8 | sequence | 0 |
| 12 | 4 | MessageType AUTH | 2 |
| 16 | 4 | flags (int32) | **200**, `AUTH_MSG_FLAG_FLOW_CONTROL_BYTES_REQUESTED` |
| 20 | 32 | mac | `HMAC(K_send, body[4..20))` |

REQUIRED: flags is exactly 200. Any other value: `ERR_CONF "flow control bytes disabled"` (`core/overlay/Peer.cpp:2005-2009`; LIVE with 0).

### 4.2 Order

We speak first. B is silent until it has our HELLO.

```
A -> B  HELLO                              unauthenticated
B -> A  HELLO                              unauthenticated
A -> B  AUTH                 seq 0
B -> A  AUTH                 seq 0         sent before B decides whether to keep us
B -> A  PEERS                seq 1         omitted if B knows no peers
B -> A  SEND_MORE_EXTENDED   seq 2         B accepted us
B -> A  GET_SCP_STATE        seq 3
```

(`core/overlay/Peer.cpp:1978-2040`; this exact order LIVE on every run. If PEERS is omitted the later sequence numbers are one lower.)

- **B's AUTH does not mean we were accepted.** B sends AUTH and PEERS first, then checks the flags and looks for a free slot. Rejection is `AUTH, PEERS, ERROR_MSG`. The proof of acceptance is the first **SEND_MORE_EXTENDED**. LIVE with flags 0: AUTH and PEERS arrived, then the error.
- From B's point of view we are authenticated once it has processed our AUTH. Before that, anything but HELLO, AUTH or ERROR_MSG is a silent drop (`Peer.cpp:1255-1263`). REQUIRED.
- We may send further messages directly after AUTH without waiting. B stops reading after HELLO and after AUTH until it has processed each (`core/overlay/FlowControlCapacity.cpp:25-32`). LIVE: SEND_MORE_EXTENDED sent directly behind AUTH was accepted.
- A second AUTH gets `ERR_MISC "out-of-order AUTH message"`.

## 5. Flow control

### 5.1 What counts

Only four **flood** types are flow-controlled (`core/overlay/OverlayManagerImpl.cpp:1119-1131`): **SCP_MESSAGE (11), TRANSACTION (8), FLOOD_ADVERT (18), FLOOD_DEMAND (19)**.

Each costs **1 message** and **`N - 44` bytes** (the XDR size of the `StellarMessage`, without v, sequence, mac and record mark; `FlowControlCapacity.cpp:215-220`). Every other type is free in both directions.

Credit is per direction, starts at **0**, and is additive. The sender needs both enough messages and enough bytes for the next message.

### 5.2 SEND_MORE_EXTENDED

N = 56:

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | v = 0 |
| 4 | 8 | sequence |
| 12 | 4 | type = 20 |
| 16 | 4 | numMessages (u32), added to B's credit |
| 20 | 4 | numBytes (u32), added to B's credit |
| 24 | 32 | mac |

- REQUIRED: numBytes != 0. Zero is a silent drop. numMessages may be 0 (`core/overlay/FlowControl.cpp:375-412`).
- REQUIRED: never send the old **SEND_MORE (16)**. It is a silent drop (LIVE).
- B may send numMessages = 0 when a network upgrade raises the transaction size (`Peer.cpp:2216-2227`).

### 5.3 What we grant to B (so it sends to us)

- Until our first grant B sends **no** SCP messages and no adverts. Its replies to GET_SCP_STATE are SCP_MESSAGEs, so they need credit too.
- CONVENTION, what core does: grant 200 messages / 300,000 bytes right after AUTH. Then, each time 40 flood messages **or** 100,000 bytes have been processed since the last grant, send a grant for exactly the amount consumed and reset both counters (`core/main/Config.cpp:278-285`, `OverlayManagerImpl.cpp:48-49, 362-400`, `FlowControl.cpp:288-328`).
- If you choose smaller numbers, keep `initial bytes - batch bytes >= largest flood message you want`, or the link can deadlock with B holding a message bigger than its remaining credit.
- **Shortcut: one grant of `numMessages = 0xffffffff, numBytes = 0xffffffff` and no regrant.** B only rejects 64-bit overflow. LIVE: 600 s, ended by us (section 8). At the rate measured on testnet (about 1.6 KB/s of counted bytes) 4 GiB lasts about 30 days; busier traffic uses it faster. When it runs out B goes quiet without an error, so grant again at reconnect or after a few billion bytes. You also lose back-pressure, so read the socket promptly.

### 5.4 What B grants to us

First grant is 200 messages and, by default, `max(300000, maxTxSize + 100000)` bytes; LIVE it is 200 / 300,000. Then one grant per 40 messages or 100,000 bytes consumed.

REQUIRED: do not exceed it. A flood message beyond the credit is a silent drop (`core/overlay/Peer.cpp:285-296`). This only matters if we send transactions, adverts, demands or SCP messages.

### 5.5 If we never grant

B queues or discards its flood messages and we receive only the free types. It has a 60 s timer, "idle timeout (no new flood requests)" (`Peer.cpp:462-467`, `core/overlay/Peer.h:73-74`). The timer is set when the connection is created, cleared by any SEND_MORE_EXTENDED, and **set again to now each time a flood message is blocked** (`FlowControl.cpp:39-40, 54-60, 84, 174-186`). On a busy network it keeps being pushed forward, so in practice it rarely fires. On a quiet one it fires after 60 s.

Do not depend on this. Without grants the ping exchange is the only traffic, so any stall that delays it by 30 s ends the connection through the idle timeout. Results in section 8.

## 6. Staying connected

### 6.1 Timers in B

B evaluates these every 5 s, starting 5 s after accept (`core/overlay/Peer.cpp:445-479`; defaults `core/main/Config.cpp:255-257`).

| Timer | Condition | Default | Result |
|---|---|---|---|
| Handshake idle | not authenticated, and nothing read **and** nothing written for the period | 2 s | silent drop |
| Idle | authenticated, nothing read **and** nothing written for the period | 30 s | silent drop |
| No flood credit | section 5.5 | 60 s | silent drop |
| Straggler | the last message handed to the socket was queued longer ago than the period | 120 s | silent drop |

- Handshake: answer B's HELLO with AUTH within 2 s. Do slow crypto (key generation, signing) before `connect()`.
- **Idle needs both directions quiet.** While B streams SCP messages to us it is never idle, even if we send nothing.
- Straggler: this happens when we stop reading the socket and B's writes stall. REQUIRED: keep draining the socket.
- These are config values. The 5 s tick, the 30 s idle timeout and the 5 s close delay match what was observed LIVE.

### 6.2 Ping

B sends GET_SCP_QUORUMSET (9) with a made-up hash every 5 s, but only when the previous one was answered (`Peer.cpp:1602-1636`). LIVE: the first arrives at 5 s, and the hash is 8 bytes followed by 24 zero bytes.

Reply with DONT_HAVE, N = 84:

| Offset | Size | Field |
|---|---|---|
| 12 | 4 | type = 3 |
| 16 | 4 | requested type = 10 (SCP_QUORUMSET) |
| 20 | 32 | the 32-byte hash, copied from the request |
| 52 | 32 | mac |

CONVENTION: B only uses it to measure latency. LIVE: a client that never replied stayed connected for 330 s because flood traffic kept the link active. Reply anyway. It costs 88 bytes per 5 s and is what keeps the link alive when nothing else flows.

### 6.3 What gets us dropped after authentication

| We send | Result | Source |
|---|---|---|
| **PEERS (5)**, even an empty list | silent drop. Only the side that accepted the connection may send PEERS (LIVE) | `Peer.cpp:1265-1270` |
| SEND_MORE (16) | silent drop (LIVE) | `Peer.cpp:1411-1420` |
| SEND_MORE_EXTENDED with numBytes 0 | silent drop | `FlowControl.cpp:393-399` |
| Unknown MessageType, or any XDR error | `ERR_DATA "received corrupt XDR"` (LIVE with type 99) | `TCPPeer.cpp:825-843` |
| Wrong sequence or MAC | `ERR_AUTH` (LIVE, both) | `Peer.cpp:1052-1070` |
| Flood message beyond credit | silent drop | `Peer.cpp:285-296` |
| ERROR_MSG | B drops us | `Peer.cpp:1752-1788` |
| Survey message with an invalid signature | `ERR_MISC` | `core/overlay/SurveyManager.cpp:806-820` |

Not grounds for a drop:

- Ignoring GET_SCP_STATE, PEERS, adverts, demands or GET_TX_SET from B. All CONVENTION. Every LIVE run ignored B's GET_SCP_STATE.
- Asking too often. More than 10 GET_SCP_STATE per window (12 ledgers, about 60 s) are ignored without a reply. GET_TX_SET and GET_SCP_QUORUMSET allow 5 requests per hash per window and about 300 in total (`Peer.cpp:61, 1452-1490`).
- Sending TRANSACTION without a prior FLOOD_ADVERT/FLOOD_DEMAND exchange. `OverlayManagerImpl.cpp:1214-1261` has no such check. LIVE: `submit` in `src/client.c` pushes every transaction this way, and validators accept them.

### 6.4 How a drop looks on the wire

1. B optionally sends ERROR_MSG. Sequence 0, zero MAC.
2. B stops reading immediately but **keeps the socket open for 5 s** (`core/overlay/TCPPeer.cpp:873-887`).
3. Then FIN, or **RST** if we sent bytes B never read (LIVE: `ECONNRESET` after AUTH crossed an error).

So a write that succeeds does not mean we are still connected, and a FIN tells you about a decision made 5 s earlier. Read and log ERROR_MSG as it arrives; an RST can discard unread receive data.

ERROR_MSG body, N = 56 + padded length: offset 12 type = 0, 16 code (int32), 20 string length (max 100), 24 string and pad, then 32 bytes mac.

| Code | Name | Strings B uses |
|---|---|---|
| 0 | ERR_MISC | "out-of-order AUTH message", "shutdown", "dropped by user", "Survey has invalid signature" |
| 1 | ERR_DATA | "received corrupt XDR", "crypto error" |
| 2 | ERR_CONF | section 2.3 rows 5-9, "flow control bytes disabled" |
| 3 | ERR_AUTH | "unexpected auth sequence", "unexpected MAC" |
| 4 | ERR_LOAD | "peer rejected", "preferred peer selected instead", "random disconnect due to out of sync" |

### 6.5 Slots, preferred peers, bans

- **An unknown, non-preferred inbound peer is authenticated normally while a slot is free.** It gets `ERR_LOAD "peer rejected"` only when inbound slots are full or the operator set `PREFERRED_PEERS_ONLY` (`OverlayManagerImpl.cpp:207-276`, `Peer.cpp:2013-2018`). LIVE: every testnet attempt with a throwaway key that passed the other checks was accepted.
- Default inbound limit: 64 authenticated (`TARGET_PEER_CONNECTIONS` 8 x 8, `core/main/Config.cpp:2215-2221`) and 444 pending. SDF's real values are unknown.
- Pending limit reached: B accepts TCP and closes at once, with no bytes (`core/overlay/PeerDoor.cpp:82-104`).
- When all of a peer's slots are taken, a preferred peer can evict us: `ERR_LOAD "preferred peer selected instead"`.
- Bans are by peerID and only made by an operator command (`core/main/CommandHandler.cpp:538`). No misbehavior bans us automatically, and there is no IP ban or reconnect penalty in this code. Backing off between reconnects is CONVENTION.

## 7. MessageType

`x/Stellar-overlay.x:91-128`. Identical in v30.0.0 and master (same XDR commit). Union arms at `295-350`.

| Value | Name | Body after the type word | Flood | Notes |
|---|---|---|---|---|
| 0 | ERROR_MSG | int32 code, string msg<100> | | never MACed |
| 2 | AUTH | int32 flags | | |
| 3 | DONT_HAVE | int32 MessageType, 32-byte hash | | |
| 5 | PEERS | u32 count (max 100), then entries: u32 ipType (0 = v4, 1 = v6), 4 or 16 bytes ip, u32 port, u32 numFailures | | we must not send it |
| 6 | GET_TX_SET | 32-byte hash | | |
| 7 | TX_SET | TransactionSet | | pre-protocol-20 form |
| 8 | TRANSACTION | TransactionEnvelope | yes | |
| 9 | GET_SCP_QUORUMSET | 32-byte hash | | also used as ping |
| 10 | SCP_QUORUMSET | SCPQuorumSet | | |
| 11 | SCP_MESSAGE | SCPEnvelope | yes | |
| 12 | GET_SCP_STATE | u32 ledgerSeq: send SCP messages from this ledger on | | 0 = every ledger B remembers, see section 9 step 10 |
| 13 | HELLO | section 2 | | never MACed |
| 16 | SEND_MORE | u32 numMessages | | obsolete, causes a drop |
| 17 | GENERALIZED_TX_SET | GeneralizedTransactionSet | | reply to GET_TX_SET today |
| 18 | FLOOD_ADVERT | u32 count (max 1000), count x 32-byte tx hash | yes | |
| 19 | FLOOD_DEMAND | u32 count (max 1000), count x 32-byte tx hash | yes | |
| 20 | SEND_MORE_EXTENDED | u32 numMessages, u32 numBytes | | |
| 21 | TIME_SLICED_SURVEY_REQUEST | signed survey struct | | safe to ignore |
| 22 | TIME_SLICED_SURVEY_RESPONSE | signed survey struct | | safe to ignore |
| 23 | TIME_SLICED_SURVEY_START_COLLECTING | signed survey struct | | safe to ignore |
| 24 | TIME_SLICED_SURVEY_STOP_COLLECTING | signed survey struct | | safe to ignore |

Unused values: 1, 4 (was GET_PEERS), 14 and 15 (old survey). Sending one is a corrupt-XDR drop. For forward compatibility, on receive verify the MAC and skip types you do not know.

## 8. Live results (testnet, 2026-12-23)

All with throwaway keys, no transactions sent.

| Client behavior | Result |
|---|---|
| Normal: grant 200/300000, regrant, answer pings | connected 170 s, ended by us. A longer run (junk HELLO, otherwise the same) was still connected at 690 s when we stopped it: 2,126 SCP_MESSAGE, 2,374 FLOOD_ADVERT, 112 regrants, 137 pings |
| Junk HELLO: ledgerVersion 0, empty version string, port 1, min version 0, expiration 2^64-1; otherwise normal | connected 330 s, ended by us |
| Grants, never answers pings | connected 330 s, ended by us. B sent exactly 1 ping |
| One grant of 2^32-1 / 2^32-1, no regrant, no ping reply, record-mark bit clear | connected 600 s, ended by us: 1,870 SCP_MESSAGE, 2,100 FLOOD_ADVERT, 1 ping. We wrote three messages in total |
| No grant, no ping reply | FIN at 40.1 s: idle drop at the 35 s tick, plus the 5 s close delay |
| Never grants, answers pings | connected 420 s on all three validators, ended by us, zero flood messages received. Shorter runs: 170 s on two validators, and one drop (FIN at 75 s) |
| Grant once, then let it run out, answers pings | one run ended by us at 170 s, one dropped (FIN at 75 s) |
| overlayVersion 42 | HELLO, then `ERR_CONF "wrong protocol version"` |
| overlayVersion 2^32-1, min 0 | accepted |
| AUTH flags 0 | AUTH, PEERS, then `ERR_CONF "flow control bytes disabled"` |
| listeningPort 0 | HELLO, then `ERR_CONF "bad address"` |
| Expired cert | no bytes, FIN at 5 s |
| Mainnet passphrase | no bytes, FIN at 5 s |
| Second connection with the same node key | HELLO, then `ERR_CONF "already-connected peer: GBGFE"` |
| Wrong MAC after AUTH | `ERR_AUTH "unexpected MAC"` |
| Skipped sequence numbers | `ERR_AUTH "unexpected auth sequence"` |
| MessageType 99 | `ERR_DATA "received corrupt XDR"` |
| Sends PEERS | no error, FIN at 5 s |
| Sends SEND_MORE (16) | no error, FIN at 5 s |

Three failures in one batch, within about a minute, that I could not reproduce:

- Two drops with FIN at 75 s (one never-grant, one grant-exhausted, on different validators), so B decided at its 70 s tick. Each client had received 8 pings, which at one per 5 s puts B's last write at about 40 s, and 30 s of silence after that is the idle timeout. On the never-grant client the eighth ping arrived only after 60 s, so delivery was stalling. The 60 s no-credit timer does not fit the grant-exhausted client, whose credit ran out after 30 s. Best guess: a network stall on our side. That is inference: no packet capture was taken, and two flood-receiving clients running at the same time stayed connected.
- One connection attempt got no reply to its HELLO and a FIN at 10.2 s (handshake idle at the 5 s tick, plus 5 s). The same test succeeded on retry. **Put a timeout of about 5 s on the handshake and retry on a new socket.**

Flood rate measured on one connection: about 3 SCP_MESSAGE/s (largest N 548) and 3.5 FLOOD_ADVERT/s (largest N 500), about 1.6 KB/s of counted bytes.

## 9. Minimal sequence

Before `connect()`: make a 32-byte Ed25519 seed, an X25519 secret and a nonce; compute both public keys, the networkID and the cert signature.

1. REQUIRED. TCP connect to port 11625. (`TCP_NODELAY` is CONVENTION.)
2. REQUIRED. Send mark `0x80000000 | (276+P)` and the HELLO body from section 2.1. Do it at once; the handshake timer starts at accept.
3. REQUIRED. Read the 4-byte mark, mask bit 31, read N bytes. Expect type 13. Type 0 means rejected: print code and string. EOF with no bytes means bad cert, passphrase or expiry, or no pending slot.
4. CONVENTION. Verify B's networkID, cert expiry, cert signature and peerID.
5. REQUIRED. Derive K_send and K_recv (section 3). Set `send_seq = recv_seq = 0`.
6. REQUIRED, within 2 s of B's HELLO. Send AUTH: 56 bytes on the wire, flags 200, `send_seq` 0, then `send_seq = 1`.
7. Read the next message. Type 0: rejected. Otherwise check `sequence == recv_seq` and the MAC with K_recv, then `recv_seq++`. Expect AUTH.
8. REQUIRED for receiving anything useful. Send SEND_MORE_EXTENDED(200, 300000), `send_seq` 1. May be sent before step 7.
9. Keep reading: PEERS (optional), then SEND_MORE_EXTENDED. **On SEND_MORE_EXTENDED we are authenticated.** `ERROR_MSG ERR_LOAD` here means no free slot: try another host.
10. Optional. Send GET_SCP_STATE to get SCP messages for recent ledgers at once. B answers with everything it holds from `ledgerSeq` upwards (`core/herder/HerderImpl.cpp`, `sendSCPStateToPeer`). The XDR comment says 0 means "the latest"; in fact **0 returns all remembered ledgers**. LIVE: 12 ledgers, 72 messages, about 29 KB, which uses 72 of a 200-message grant. For less, pass the `ledgerSeq` B sent in its own GET_SCP_STATE or a higher one. Without this request new SCP messages still arrive within about a second.

Then loop forever:

| On receiving | Do | Status |
|---|---|---|
| any message except type 0 | check sequence and MAC, `recv_seq++` | needed to stay in sync |
| 0 ERROR_MSG | log, close, reconnect | |
| 8, 11, 18, 19 (flood) | `msgs += 1; bytes += N - 44`. At 40 messages or 100,000 bytes send SEND_MORE_EXTENDED(msgs, bytes) and reset both | REQUIRED to keep data flowing, unless you used the one-time maximum grant |
| 9 GET_SCP_QUORUMSET | send DONT_HAVE(10, hash) | CONVENTION, recommended |
| 6 GET_TX_SET | send DONT_HAVE(17, hash). B prefers peers that sent it the SCP message, but may ask any peer (`core/overlay/Tracker.cpp:95-200`); without a reply it asks someone else after 1.5 s. Never seen LIVE | CONVENTION |
| 20 SEND_MORE_EXTENDED | add to our credit; only needed if we send flood messages | |
| anything else | ignore | |

**Absolute minimum keep-alive:** after AUTH send one SEND_MORE_EXTENDED(0xffffffff, 0xffffffff), then only read. No timers and no other writes are needed while the network produces traffic.

On our side, treat 30 s without a single byte as a dead connection and reconnect. CONVENTION.

## 10. Test vectors

Real testnet handshake (core-testnet1, 2026-12-23). Recomputed with a second, independent implementation; every value below matched, and B accepted our MAC.

Inputs:

```
passphrase       "Test SDF Network ; September 2015"
node seed        0101010101010101010101010101010101010101010101010101010101010101
x25519 secret a  0202020202020202020202020202020202020202020202020202020202020202
nonce nA         0303030303030303030303030303030303030303030303030303030303030303
ledgerVersion 30, overlayVersion 43, overlayMinVersion 43
versionStr "bare-stellar" (12 bytes, no pad), listeningPort 11625
expiration       4102444800  (2100-01-01, 00000000f4865700)
```

The expiration is far away, so this HELLO is accepted as is, today, by any testnet node. The seed is public: only one client at a time can use it (section 2.3 row 9). Do not ship it.

Derived:

```
node public      8a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c
x25519 public A  ce8d3ad1ccb633ec7b70c17814a5c76ecd029685050d344745ba05870e587d59
cert preimage    cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd472
                 0000000300000000f4865700
                 ce8d3ad1ccb633ec7b70c17814a5c76ecd029685050d344745ba05870e587d59
cert hash h      0d9fcf5bf2cfd0a80e66aa9f107e121e8637bc2d5f40909061c60ce3187ecca4
cert sig         0665c4ba97419c67216969ae410ec566aa81b29d1b7c894e82ecd6be146abd42
                 bbd34cd6aa3c00a3df336463b844be781d959dad0169dbf35314fe505e669806
```

Our HELLO, all 292 bytes on the wire (mark first):

```
80000120
00000000 0000000000000000 0000000d
0000001e 0000002b 0000002b
cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd472
0000000c 626172652d7374656c6c6172
00002d69
00000000 8a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c
ce8d3ad1ccb633ec7b70c17814a5c76ecd029685050d344745ba05870e587d59
00000000f4865700
00000040 0665c4ba97419c67216969ae410ec566aa81b29d1b7c894e82ecd6be146abd42
         bbd34cd6aa3c00a3df336463b844be781d959dad0169dbf35314fe505e669806
0303030303030303030303030303030303030303030303030303030303030303
0000000000000000000000000000000000000000000000000000000000000000
```

B's HELLO as received, body only (340 bytes, mark was `80000154`). Feed it to your parser and cert check:

```
00000000 0000000000000000 0000000d
0000001e 0000002b 0000002b
cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd472
0000003e 7374656c6c61722d636f72652033302e312e3020283262353836303835633035
         6362346238363234633034346165333230376434613930323435633164290000
00002d69
00000000 d57269d96250f7496d079be2e8351236efffe8d39c2e06bfabb1421f17fc671c
6272c991d14e5fe5a8dc46b6ca5983e68cf836d597535d303bf748e40ac4583b
000000006b2be691
00000040 fac98da94bfa070fd430c99c3aac48ede39528605de7e51246736537c2fedbee
         6bf6caeff7a76bb44eae08b573e4236218cac867b55a556f37302c5ba093ca04
629350fd8a02c6718d54aa7aab6cb890f95b0fde103a3cdbd90163c55b2547c7
0000000000000000000000000000000000000000000000000000000000000000
```

Keys:

```
q = X25519(a,B)  2a1148543b86d6384936649e8f5e9efaf8fb5d64bdc900826eae263f01581425
K (extract)      918c8c8743a8e96396232d5fce7a1acf2d98554b91bb45f8e5c143aef895a472
K_send           773814d144a134bdeef21ac4e3869b570562f4fe1a325e7f23df08c2ca6e87e5
K_recv           ff55180a9974916e8d4aa6652e6bfbdfdc047ef5eb72614b2352aeede727a699
```

First messages, full frames:

```
our AUTH, seq 0
  MAC input      0000000000000000 00000002 000000c8
  MAC            9b4d66ebeaf7f222c6d20506481017b1ad01982c080566aeb5d656e8477c0d8f
  frame          80000034 00000000 0000000000000000 00000002 000000c8
                 9b4d66ebeaf7f222c6d20506481017b1ad01982c080566aeb5d656e8477c0d8f

B's AUTH, seq 0 (as received; verifies with K_recv)
  frame          80000034 00000000 0000000000000000 00000002 000000c8
                 1a01ae945b697477f73d692531022296fa8f03069aead0b2c72e157a74127738

our SEND_MORE_EXTENDED(200, 300000), seq 1 (computed, same K_send)
  frame          80000038 00000000 0000000000000001 00000014 000000c8 000493e0
                 1f9a535c66f8e74a059ff8793cce85ec20d0cd3a5509e0497c5a6858d0dfd52f
```

## 11. Not verified

- 30.1.0 source is not public. Its overlay constants were checked only through the behavior above.
- SDF's inbound limits and timeouts, and `ERR_LOAD` itself: never triggered.
- The 60 s no-credit timer and the 120 s straggler timer: from source, never seen to fire.
- Exceeding B's flood credit, oversized frames, bans: from source only.
- The 30 days in section 5.3 is an extrapolation from a 90 s measurement.
- The cause of the two drops at 75 s in section 8.
