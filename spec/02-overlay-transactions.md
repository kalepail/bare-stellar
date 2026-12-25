# 02. Overlay: transactions and inclusion

Covers everything after the overlay connection is authenticated: submitting a transaction, what the peer does with it, and proving it was included. Handshake, framing, HMAC and sequence numbers are in the overlay wire spec.

**Sources.** Citations are `path:line` relative to `reference/stellar-core/src`, tag v30.0.0 (0e49751a). "master" means `reference/stellar-core-master/src` (c4e35bff).

**Evidence labels.**

| Label | Meaning |
|---|---|
| (code) | Read in v30.0.0 C++. Default when no label is given. |
| (live) | Observed on testnet against core-testnet1, 2 and 3, all `stellar-core 30.1.0 (2b586085c05cb4b8624c044ae3207d4a90245c1d)`. The captures are from 2026-12-23 and only listened. What is said about our own transactions comes from the client in `src/`, which sends them. |
| (inferred) | Follows from the code but was not exercised. |

Live state at capture: ledger 6402688 to 6402822, protocol 30, one ledger every 5.0 s.

---

## 0. The short version

1. Send `TRANSACTION` directly. No advert is needed.
2. The peer never says whether it accepted the transaction. Sending `FLOOD_DEMAND` for its hash is a usable probe: the peer echoes the transaction if it is queued and stays silent if not.
3. Grant flood capacity with `SEND_MORE_EXTENDED`, or no SCP messages arrive.
4. Collect `EXTERNALIZE` statements. When 2 of the 3 pinned testnet validators have signed the same value for a slot, that slot is final.
5. Read `txSetHash` from that value, send `GET_TX_SET`, check that SHA-256 of the reply equals the hash, and look for the envelope in it.
6. That proves **inclusion**, not **success**. The overlay never carries results. They are in public files, which can be authenticated against overlay data (section 5).

---

## 1. Submission

### 1.1 Message layouts

All integers are big-endian. These are `StellarMessage` bodies, starting with the `MessageType` discriminant (`protocol-curr/xdr/Stellar-overlay.x:295-350`).

```
TRANSACTION         u32 8  | TransactionEnvelope
FLOOD_ADVERT        u32 18 | u32 n (<=1000) | n * 32-byte hash
FLOOD_DEMAND        u32 19 | u32 n (<=1000) | n * 32-byte hash
SEND_MORE_EXTENDED  u32 20 | u32 numMessages | u32 numBytes
GET_TX_SET          u32 6  | 32-byte txSetHash
GENERALIZED_TX_SET  u32 17 | GeneralizedTransactionSet
GET_SCP_QUORUMSET   u32 9  | 32-byte qSetHash
SCP_QUORUMSET       u32 10 | SCPQuorumSet
SCP_MESSAGE         u32 11 | SCPEnvelope
GET_SCP_STATE       u32 12 | u32 ledgerSeq
DONT_HAVE           u32 3  | u32 MessageType | 32-byte reqHash
```

### 1.2 Two different transaction hashes

| Name | Preimage | Used for |
|---|---|---|
| Full hash | `SHA256(TransactionEnvelope XDR)`, signatures included, no network ID | `FLOOD_ADVERT`, `FLOOD_DEMAND`, the peer's queue and ban list |
| Contents hash (the usual "tx hash") | `SHA256(networkID ‖ u32 2 ‖ Transaction XDR)`; for a fee bump `u32 5` and the `FeeBumpTransaction` | Signing, and `transactionHash` in result sets |

`transactions/TransactionFrame.cpp:143-180`, `transactions/FeeBumpTransactionFrame.cpp:616-634`. Envelope types: TX_V0 0, SCP 1, TX 2, AUTH 3, SCPVALUE 4, TX_FEE_BUMP 5 (`protocol-curr/xdr/Stellar-ledger-entries.x:656-669`). Advertising the contents hash is a silent failure: nobody can match it. Section 8.3 has both hashes for two real transactions.

### 1.3 Direct push is accepted

`Peer::recvTransaction` passes the transaction straight to the herder and never checks that it was demanded (`overlay/Peer.cpp:1579-1588`, `overlay/OverlayManagerImpl.cpp:1215-1261`). Advert then demand is how core nodes relay to each other. It is optional for us. (live) `submit` in `src/client.c` pushes every transaction this way.

The advert path, if ever wanted:

- Peer collects adverts and demands on a 200 ms timer (`main/Config.cpp:269`, `overlay/TxDemandsManager.cpp:122`).
- It does not demand a hash that is queued, banned, or already demanded from this peer (`overlay/TxDemandsManager.cpp:71-107`). That history lasts 60 s (`:134`), so a missed demand is not repeated to us.
- We must then answer with `TRANSACTION`.

Direct push costs one message and avoids all of that.

### 1.4 Limits

| Limit | Value | Source |
|---|---|---|
| Flood capacity the peer gives us | 200 messages and 300000 bytes at start (live), replenished by its `SEND_MORE_EXTENDED` | `overlay/OverlayManagerImpl.cpp:48` |
| Exceeding it | Connection dropped | `overlay/Peer.cpp:285-296` |
| What counts | `TRANSACTION`, `SCP_MESSAGE`, `FLOOD_ADVERT`, `FLOOD_DEMAND` only | `overlay/OverlayManagerImpl.cpp:1121-1130` |
| Classic transaction size | 100 KiB | `overlay/Peer.h:38` |
| Any message | 5 MiB from protocol 29, 16 MiB before | `overlay/Peer.h:26-27`, `overlay/TCPPeer.cpp:674-695` |

The byte count for flow control is the XDR size of the `StellarMessage`, without the sequence, MAC or frame header.

### 1.5 What happens to a bad transaction

| Case | Peer's reaction |
|---|---|
| Undecodable XDR | `ERROR_MSG` "received corrupt XDR" and drop (`overlay/TCPPeer.cpp:825-853`) |
| Decodes, but fails admission for any reason | Debug log on the peer. **No reply, no drop, no peer ban** (`overlay/OverlayManagerImpl.cpp:1229-1240`) |
| Peer not synced | Silently ignored, along with adverts and demands (`overlay/Peer.cpp:1194-1202`) |
| Peer overloaded | `TRANSACTION` is in a droppable scheduler queue, so it can vanish (`overlay/Peer.cpp:1107-1114`) |

Peer bans are only created by an operator command (`main/CommandHandler.cpp:538`). Transaction *hashes* do get banned; see 2.4.

### 1.6 Acceptance probe

`FLOOD_DEMAND` is answered from the peer's queue with no check that it advertised the hash or that we are not the sender (`overlay/TxDemandsManager.cpp:271-365`). So send `TRANSACTION`, then `FLOOD_DEMAND { full hash }`. Both use the same in-order scheduler queue.

| Outcome | Meaning |
|---|---|
| `TRANSACTION` comes back with identical bytes | It passed every check in section 2 and is queued |
| Silence for about 1 s | Rejected, already included, banned, peer unsynced, or dropped under load. No `DONT_HAVE` is sent |

(live) 60 of 60 advertised hashes demanded this way were echoed. Five re-demanded 4 s after inclusion got no answer, and a made-up hash got no answer. Our own pushed transaction comes back the same way, within about 20 to 70 ms once a peer has accepted it.

The echo is a flood message, so it needs our `SEND_MORE_EXTENDED` grant first.

A second check: the sending peer never adverts our transaction back to us, because we are in its `mPeersTold` set (`overlay/Floodgate.cpp:78`, `:115`). A connection to a *different* validator that receives a `FLOOD_ADVERT` with our full hash proves propagation.

---

## 2. Queue admission

### 2.1 Before the queue

1. If the source account already has a transaction in the *other* queue (classic vs Soroban): TRY_AGAIN_LATER (`herder/HerderImpl.cpp:660-682`).
2. Otherwise it goes to the classic or the Soroban queue (`herder/HerderImpl.cpp:683-700`).

### 2.2 `TransactionQueue::tryAdd` and `canAdd`, in order

`herder/TransactionQueue.cpp:304-517` and `:656-729`.

| # | Check | Result if it fails | Hash banned |
|---|---|---|---|
| 1 | Fee fields well-formed | txMALFORMED | no |
| 2 | Full hash not banned (`:314`) | TRY_AGAIN_LATER | already |
| 3 | Operation type not filtered by config (`:319`) | FILTERED | no |
| 4 | Soroban footprint has no filtered key (`:323`) | FILTERED | no |
| 5 | Full and inclusion fee not negative (`:328`) | txMALFORMED | no |
| 6 | Source has nothing queued (`:343-416`), see 2.3 | varies | no |
| 7 | Fits the queue, or outbids something (`:429`) | txINSUFFICIENT_FEE or TRY_AGAIN_LATER | **yes** (`:433`) |
| 8 | Full validity check (`:463`), see 2.5 | the validation error | no |
| 9 | Fee source can pay this plus its other pending fees (`:488`) | txINSUFFICIENT_BALANCE | no |
| 10 | Before protocol 25 only: no memo or muxed account on Soroban (`:498`) | txSOROBAN_INVALID | no |

None of these results is visible to us. The table is for diagnosis and for getting it right first time.

A validity failure (8) does not ban the hash, so the same bytes can be resent once the cause is gone, for example after the account is funded. A fee failure (7) bans it for 10 ledgers. Changing the fee changes the hash, so the ban does not block a re-signed transaction.

### 2.3 One transaction per source account

With a transaction already queued for the source (`herder/TransactionQueue.cpp:349-414`):

- identical: DUPLICATE, which is harmless;
- lower sequence number: txBAD_SEQ;
- anything that is not a fee bump: TRY_AGAIN_LATER, **even with a valid next sequence number**;
- a fee bump with the same sequence number and at least 10 times the inclusion fee rate (`:52`, `:239-247`): replaces the old one.

The tx set enforces the same rule across both phases (`herder/TxSetFrame.cpp:2200-2219`). So one source account gets **one transaction per ledger**. Wait for inclusion before sending the next, and wait until *that peer* has closed the ledger, since validation uses its last closed state.

### 2.4 Fees, age and bans

- Minimum inclusion fee: `baseFee × max(1, numOps)` (`transactions/TransactionUtils.cpp:1999-2009`). A fee bump counts one extra operation. For Soroban, inclusion fee = `fee − resourceFee` (`transactions/TransactionFrame.cpp:379`).
- Queue capacity is 2 ledgers' worth of resources (`herder/TxQueueLimiter.cpp:61-65`, `main/Config.cpp:209-211`). When it is full, a newcomer must beat the cheapest entries, and must also beat anything evicted since the last ledger (`herder/TxQueueLimiter.cpp:156-170`).
- (live) In 20 consecutive ledgers, both phases had `baseFee = 100`, so there was no surge pricing. Bidding above 100 is insurance; the network charges the set's base fee.
- Age: each closed ledger adds 1. At age 4 the transaction is dropped and its hash banned (`herder/HerderImpl.cpp:64-65`, `herder/TransactionQueue.cpp:886-942`).
- Bans last 10 ledgers, about 50 s. Included transactions are banned too (`herder/TransactionQueue.cpp:810-812`), which is why a re-push after inclusion does nothing.

### 2.5 Validity check order

`transactions/TransactionFrame.cpp:1241-1500`, `:1581-1728`, `:1886-1907`, `:1923`:

1. XDR parses under the current protocol, else txMALFORMED.
2. Envelope type. **TX_V0 is rejected from protocol 13; use `ENVELOPE_TYPE_TX` (2)**.
3. At least one operation. Soroban: exactly one operation, resources within network limits, `resourceFee ≤ fee`, `resourceFee ≥` the computed fee, no duplicate footprint keys.
4. Time and ledger bounds: txTOO_EARLY, txTOO_LATE.
5. Minimum inclusion fee, account exists, no frozen keys.
6. Sequence number is exactly `account.seqNum + 1` (`:1604`). If `minSeqNum` is set, any number above the account's will do, as long as the account's is at least `minSeqNum` (`:1599`).
7. `minSeqAge` and `minSeqLedgerGap`, signatures, fee balance.
8. Each operation's own checks, then no unused signatures (txBAD_AUTH_EXTRA).

**`maxTime` needs headroom.** Admission requires `maxTime ≥ now + 2 × expected close time`, about 10 s (`transactions/TransactionUtils.cpp:1383-1400`, `transactions/TransactionUtils.h:106`). Use 60 s or more.

**`maxLedger` needs no clock.** A transaction with `ledgerBounds.maxLedger` M is valid only in ledgers before M (`transactions/TransactionFrame.cpp:1189-1193`). Set one of the two: it is what makes a definite "never included" possible (4.7). `tx_begin` in `src/tx.c` sets `maxLedger` and no `maxTime`.

---

## 3. From queue to nominated set

1. About every 5 s a validator's trigger fires. It takes *all* transactions from both queues (`herder/HerderImpl.cpp:1652-1692`), drops invalid ones, applies surge pricing, and builds the set (`herder/TxSetFrame.cpp:837-999`).
2. It nominates a `StellarValue` holding the set's hash. Watcher nodes stop before this step and only relay (`herder/HerderImpl.cpp:1844-1849`), so push to a validator.
3. SCP picks one value. Our transaction is in if the winning validator had it at trigger time.

**How long.** Normally the next ledger. (live) 60 tracked transactions, advertised 1.1 to 3.5 s before the next set arrived, were all in that set. Up to 4 ledgers is possible under fee pressure, after which it is dropped.

Pushing to all three testnet validators removes the dependency on relay timing between them. It is safe: duplicates are ignored.

---

## 4. Confirming inclusion

### 4.1 Requests

**`GET_SCP_STATE { ledgerSeq }`** returns the peer's current envelopes for every slot ≥ `ledgerSeq`, each as a separate `SCP_MESSAGE` (`herder/HerderImpl.cpp:1023-1109`).

- The XDR comment says 0 means "the latest". **It does not.** 0 returns every remembered slot, *oldest first*. (live) It returned 12 slots, so the first EXTERNALIZE received was 57 s old.
- The most recent checkpoint slot is sent separately, 2 s later (`herder/HerderImpl.cpp:1064-1108`). (live) Slot 6402688 arrived after 6402720. **Always take the maximum slot, never the last one received.**
- At most 10 requests per 60 s window; extra ones are silently ignored (`overlay/Peer.cpp:61`, `:1741-1746`).
- It is optional. Live envelopes are pushed anyway once we grant capacity. It is useful for a fast start and for catching a ledger we missed.

**`GET_TX_SET`** returns `GENERALIZED_TX_SET`, or `DONT_HAVE` with type 17 (`overlay/Peer.cpp:1512-1558`).

- The same hash is answered 5 times per 60 s window, then silence (`overlay/Peer.cpp:1453-1490`). (live) Confirmed: requests 1 to 5 answered, 6 and 7 not.
- Tx sets are kept for about 12 ledgers plus the last checkpoint (`herder/PendingEnvelopes.cpp:803-810`). **Fetch within 60 s.**

**`GET_SCP_QUORUMSET`** returns `SCP_QUORUMSET` or `DONT_HAVE` with type 10. Same rate limit. The hash is SHA-256 of the `SCPQuorumSet` XDR (`overlay/Peer.cpp:1681`).

All three can also be dropped when the peer is overloaded (`overlay/Peer.cpp:1117-1122`), so use a timeout and retry, preferably on another peer.

### 4.2 SCPEnvelope

`protocol-curr/xdr/Stellar-SCP.x:12-85`.

```
SCPEnvelope:
  u32 0 | 32 nodeID                  NodeID (PUBLIC_KEY_TYPE_ED25519)
  u64 slotIndex                      the ledger number
  u32 type                           0 PREPARE, 1 CONFIRM, 2 EXTERNALIZE, 3 NOMINATE
  ... pledges ...
  u32 64 | 64 signature

EXTERNALIZE pledges:
  u32 commit.counter
  u32 len | value | pad to 4         StellarValue XDR
  u32 nH
  32  commitQuorumSetHash
```

For other types it is enough to skip the envelope: the frame length already bounds it.

**Signature.** Ed25519 over these raw bytes, *not* over a hash of them (`herder/HerderImpl.cpp:2880-2897`):

```
networkID(32) ‖ 00000001 ‖ SCPStatement XDR
```

The statement is the envelope minus its last 68 bytes. (live) Every envelope received verified this way. For the vector in 8.1, verifying over SHA-256 of the same bytes fails.

### 4.3 StellarValue

`protocol-curr/xdr/Stellar-ledger.x:13-74`.

```
32  txSetHash
u64 closeTime            seconds
u32 nUpgrades (<=6)      then each: u32 len (<=128) | bytes | pad to 4
u32 type
  0 BASIC            nothing                      never valid in SCP
  1 SIGNED           nodeSig                      before protocol 30
  2 EMPTY_TX_SET     32 txSetHash | 32 prevHash | u32 prevVersion | nodeSig
  3 SIGNED_MS        u64 closeTimeMs | nodeSig    protocol 30, the normal case
  4 EMPTY_TX_SET_MS  u64 closeTimeMs | 32 txSetHash | 32 prevHash | u32 prevVersion | nodeSig
nodeSig = u32 0 | 32 nodeID | u32 64 | 64 signature
```

(live) Testnet uses type 3. All 128 archived headers checked were type 3 as well. A decoder that knows only types 0 and 1 fails on every current envelope.

> **Trap: types 2 and 4 mean no transactions were applied.** Validators can agree to drop a tx set they could not download in time. The outer `txSetHash` is then all zeros and the *dropped* set's hash is the inner `txSetHash` (`herder/HerderSCPDriver.cpp:728-758`). Finding our transaction in the inner set proves nothing. Treat these ledgers as empty.

The value's own signature proves which validator proposed it. It is not needed for confirmation. For completeness, it is Ed25519 over raw bytes (`herder/HerderImpl.cpp:2906-2930`):

```
networkID ‖ 00000004 ‖ txSetHash ‖ u64 closeTime [‖ u64 closeTimeMs   types 3 and 4 only]
```

For types 2 and 4 the *inner* hash is used. Upgrades are not covered.

### 4.4 The full trustless rule

Core externalizes when a quorum has confirmed the commit (`scp/BallotProtocol.cpp:1605-1693`, `scp/Slot.cpp:439-445`). In that test, a node that sent EXTERNALIZE counts with the quorum set `{itself}` (`scp/Slot.cpp:322-325`). So using EXTERNALIZE statements only, the general rule in `LocalNode::isQuorum` (`scp/LocalNode.cpp:199-238`) reduces to:

> Slot N has value V if the set of nodes with a valid signed EXTERNALIZE for (N, V) satisfies **our own** quorum set.

`satisfies(q, S)`: count validators of `q` in `S`, plus inner sets that are satisfied; true when the count reaches `threshold` (`scp/LocalNode.cpp:93-122`).

Steps:

1. **Choose our quorum set.** This is a trust decision that no message can make for us. On testnet the network uses this one (live, 120 bytes, hash `59d361ae…d669`):

   | Threshold | Validator node ID |
   |---|---|
   | 2 of 3 | `d57269d96250f7496d079be2e8351236efffe8d39c2e06bfabb1421f17fc671c` (core-testnet1) |
   | | `a824cd18bc9d75064d299a5b5baca43bc3aa2f326938153d8c2f9bb5cb6df033` (core-testnet2) |
   | | `b55d10b2bb7d284ed5c03a47a5e1b590c90f578355471cc4507bbe8204d23c8b` (core-testnet3) |

2. For each EXTERNALIZE with slot N, ignore node IDs outside the set, then verify the signature.
3. Require `commit.counter > 0` and `nH ≥ commit.counter` (`scp/BallotProtocol.cpp:327-338`).
4. Group by the exact `value` bytes. When 2 distinct nodes agree, V is final.

**Assumes** the pinned validators are not colluding to lie, and that our pinned list is right. The peer we talk to needs no trust: it can withhold envelopes but not forge them.

**A single peer is enough.** It relays the other validators' envelopes. (live) On one connection, all 3 validators' EXTERNALIZE for each slot arrived, within about 150 ms of each other.

Waiting for the CONFIRM-based quorum as core does would only save milliseconds and needs the ballot interval logic. Not worth it.

### 4.5 Cheaper rules

| Rule | Assumes |
|---|---|
| 2 of 3 pinned validators, signatures checked | A quorum is honest. **Recommended**: two Ed25519 verifications per ledger |
| 1 pinned validator, signature checked | That one validator is honest and not faulty |
| No signature check, but the peer's node ID from the handshake is pinned | Same as above. The MAC authenticates the peer, and it only relays envelopes it verified. Needs no Ed25519 verification beyond the handshake |
| No signature check, unpinned peer | The peer and DNS. A malicious peer can fake everything |

### 4.6 The tx set

`protocol-curr/xdr/Stellar-ledger.x:186-256`.

```
u32 1                               GeneralizedTransactionSet v1
32  previousLedgerHash              SHA256(LedgerHeader N-1)
u32 2                               phases: always exactly 2
phase 0 (classic):
  u32 0
  u32 nComponents
    u32 0                           TXSET_COMP_TXS_MAYBE_DISCOUNTED_FEE
    u32 hasBaseFee [| i64 baseFee]
    u32 nTxs | TransactionEnvelope * nTxs
phase 1 (Soroban, protocol 23+):
  u32 1
  u32 hasBaseFee [| i64 baseFee]
  u32 nStages
    u32 nClusters
      u32 nTxs | TransactionEnvelope * nTxs
```

Before protocol 23, phase 1 has the phase 0 format. From 23 on a set like that is invalid (`TxSetPhaseFrame::checkValidSoroban` in `herder/TxSetFrame.cpp`). From protocol 30, `hasBaseFee` is 0 when there are no stages (`herder/TxSetFrame.cpp:114-120`).

**Hash.** SHA-256 of everything from the leading `u32 1`, i.e. the message body without its `MessageType` (`herder/TxSetFrame.cpp:783`). It must equal `txSetHash` from the confirmed value.

**Finding our transaction.** Envelopes have no length prefix, so walking the set means knowing the shape of every operation type, including Soroban. `find` in `src/walk.c` does that, and a match counts only where an envelope belongs. The shortcut without a parser: XDR is canonical and the set carries our envelope byte for byte, so search for our exact envelope bytes at 4-byte alignment.

- (live) The search matched all 60 tracked transactions, all at offset 0 mod 4.
- Both ways also find our transaction inside a fee bump someone else wrapped around it, because the inner envelope has the same bytes.
- Caveat of the search: someone could embed a copy of our envelope as data in another transaction, giving a false positive. For our own fresh transaction this takes a deliberate attack. Walking the set rules it out.

**Size.** (live) Sets fetched over the overlay ran from 37 KB to 869 KB, and two archived checkpoints (128 ledgers) held sets from 19 KB to 877 KB. The ceiling is about 4 MB of transactions (`overlay/Peer.h:28-32`). A fixed small buffer will fail. Two options: allocate 5 MiB, or stream. Streaming works because HMAC-SHA256, SHA-256 and the substring search are all incremental; accept the result only after the MAC and the hash check out.

`TX_SET` (type 7), the legacy format, is only sent before protocol 20. Ignore it.

### 4.7 Deciding "not included"

- Not in set N: keep watching N+1, N+2 and so on. Every slot must be checked. If one was missed, recover it with `GET_SCP_STATE { N }` within about 12 ledgers.
- **Definite no:** a ledger with `closeTime > maxTime`, or ledger `maxLedger - 1`, is confirmed, and every slot from submission up to it was checked without a match (`transactions/TransactionFrame.cpp:1182-1193`). The transaction can never be included, and it did not consume a sequence number.
- Without `maxTime` or `maxLedger` there is no definite no. After 4 ledgers the peers have dropped it, but anyone holding the bytes can resubmit it.

---

## 5. Results and ledger state

**The overlay does not reveal the transaction result, and does not reveal ledger state.** No message in `StellarMessage` (`protocol-curr/xdr/Stellar-overlay.x:295-350`) carries a `TransactionResult`, `LedgerHeader`, ledger entry, balance or sequence number. An included transaction may have failed. It still pays its fee and uses its sequence number.

What the overlay does give is one commitment: set N+1's `previousLedgerHash` is SHA-256 of ledger header N, and header N contains `txSetResultHash`. That authenticates results fetched from anywhere.

### 5.1 Lowest-level source: a history archive

Static gzip files over HTTP. No API and no server logic.

There is a faster source, also outside the overlay: one public file per ledger, there about 8 s after it closes. The same chain authenticates it. The client uses that one (`src/store.c`, [spec/18](18-what-a-ledger-did.md)).

```
http://history.stellar.org/prd/core-testnet/core_testnet_001/{cat}/{aa}/{bb}/{cc}/{cat}-{aabbccdd}.xdr.gz
aabbccdd = (ledgerSeq | 63) as 8 hex digits;  cat = ledger, results or transactions
```

(live) **Plain HTTP on port 80 works, so no TLS is needed**, and since everything is checked against a hash, plain HTTP loses no integrity. The client does need a gzip inflater. Files are a series of XDR records, each with a 4-byte length whose top bit is set.

Verification chain for a transaction in ledger N:

1. Ledger N+1 is confirmed as in 4.4, its tx set fetched and hash-checked. Take `previousLedgerHash`.
2. From the `ledger` file, the record for N is `32 hash | LedgerHeader | u32 0`. Check `SHA256(LedgerHeader) == previousLedgerHash`.
3. Read `txSetResultHash` from the header. It follows `u32 ledgerVersion | 32 previousLedgerHash | StellarValue`. At offset 196 with a type 3 value and no upgrades.
4. From the `results` file, the record for N is `u32 ledgerSeq | TransactionResultSet | u32 0`. Check `SHA256(TransactionResultSet) == txSetResultHash`.
5. Find the entry whose `transactionHash` is our **contents** hash. Its `TransactionResult` starts `i64 feeCharged | i32 code`. 0 is txSUCCESS, and 1 is txFEE_BUMP_INNER_SUCCESS.

(live) Steps 2 to 4 checked for all 64 ledgers of checkpoint 6402751. Step 1's link matched for all 20 captured sets in that range.

**Delay.** Files are published once per 64 ledgers, so up to 320 s of waiting. (live) The checkpoint's files appeared about 8 s after its last ledger closed. Ledgers with no transactions have no `results` record.

### 5.2 Success from the overlay alone, classic only (inferred)

End the transaction with a `BumpSequence` to S+K, with K > 1. If the transaction fails, its operations are rolled back and the sequence is S+1. If it succeeds, the sequence is S+K. A second transaction with sequence S+K+1 is valid only in the success case (`transactions/TransactionFrame.cpp:1604`), and validators reject sets holding invalid transactions. So the second one being *included* proves the first *succeeded*.

This costs a second transaction and was not tested. It does not work for Soroban, which allows only one operation per transaction (`transactions/TransactionFrame.cpp:735`). For Soroban, use 5.1.

### 5.3 Sequence number

The overlay does not carry the source account's sequence number. For the exact next number it has to come from archive state or from outside. With `minSeqNum` 0 any higher number is valid, so it need not be known: `pick` in `src/client.c` derives one from the ledger number. For an account created in ledger L and unused since, it is `L << 32`, so the first transaction uses `(L << 32) + 1`. The vector in 8.3 shows this: sequence 4380866641921 is `(1020 << 32) + 1`.

---

## 6. Current ledger number and close time

- **Last closed ledger** = the highest slot confirmed by 4.4. Close time = `closeTime` in its value (`closeTimeMs` for milliseconds).
- **Ledger being decided** = that + 1. This is also what a peer validates `ledgerBounds` against.
- NOMINATE, PREPARE and CONFIRM for slot N mean N is *not* closed yet. Do not use their close time.
- (live) `closeTime` advances by exactly 5 s per ledger. EXTERNALIZE arrived 0.8 to 1.4 s after the stated close time, including any error in the local clock.
- A rough answer without SCP: right after authentication the peer sends `GET_SCP_STATE { n }` with a recent ledger number. (live) `n` was 2 behind the peer's newest externalized slot. Unauthenticated by quorum, so use it only as a hint.
- `HELLO.ledgerVersion` (30) is the highest protocol the peer *supports*, not the network's current one.

---

## 7. Minimal sequence

Per item: **REQUIRED** means the remote enforces it or it cannot work otherwise. **VERIFY** means the remote does not care, but skipping it breaks our own guarantee. **CONVENTION** is optional.

| # | Step | Status |
|---|---|---|
| 0 | Handshake done. Advertise overlay version 43 and min 43 | REQUIRED by 30.1.0 (its min is 43) |
| 1 | Check the peer's node ID is in our pinned list | VERIFY for the cheap rules, else CONVENTION |
| 2 | Send `SEND_MORE_EXTENDED { numMessages, numBytes }`, numBytes > 0 | REQUIRED to receive SCP. numBytes = 0, or the old `SEND_MORE` (16), gets us dropped (`overlay/FlowControl.cpp:376-412`) |
| 3 | Refill the grant as messages arrive | CONVENTION. (live) One grant of `ffffffff, ffffffff` lasted a 45 s session with no refill |
| 4 | `GET_SCP_STATE { 0 }`, take the highest slot | CONVENTION, gives a fast ledger number |
| 5 | Build and sign: type TX, sequence = account + 1 or any higher one with `minSeqNum` set, fee ≥ minimum, `maxLedger` or maxTime ≥ now + 60 s | REQUIRED (section 2), except that the last bound itself is optional |
| 6 | Send `TRANSACTION` | REQUIRED |
| 7 | Send `FLOOD_DEMAND { full hash }`; expect the echo within about 1 s | CONVENTION, and the only acceptance signal |
| 8 | No echo: push to another validator, or stop and diagnose | CONVENTION |
| 9 | For each slot after submission, collect EXTERNALIZE and apply 4.4 | VERIFY |
| 10 | If the value is type 2 or 4, the ledger is empty: go to the next slot | VERIFY |
| 11 | `GET_TX_SET { txSetHash }`, once per hash, within 60 s | REQUIRED |
| 12 | `SHA256(set) == txSetHash` | VERIFY |
| 13 | Look for our envelope (4.6). Found: **included in slot N** | done |
| 14 | Not found: next slot, until one of the two bounds is passed (4.7) | VERIFY |
| 15 | For success or failure: section 5.1 | outside the overlay |

Things that can safely be ignored while waiting: `PEERS`, `FLOOD_ADVERT`, the peer's `GET_SCP_STATE`, and its `GET_SCP_QUORUMSET` every 5 s, which is a latency ping with a fake hash (`overlay/Peer.cpp:388-395`, `:1591-1600`). No penalty for not answering was found in the code.

Timeouts that apply to us (`overlay/Peer.cpp:446-479`): 30 s with no traffic in *either* direction; 60 s with our flood grant used up (`overlay/Peer.h:73`); 120 s if we stop reading.

---

## 8. Test vectors

`networkID = SHA256("Test SDF Network ; September 2015")`
`= cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd472`

### 8.1 SCP envelope, slot 6402721, EXTERNALIZE (live, protocol 30, 320 bytes)

```
00000000d57269d96250f7496d079be2e8351236efffe8d39c2e06bfabb1421f17fc671c000000000061b2a10000000200000001000000a07f8efb8497be2880
cc35034926f4b2c0998eced385f78d8f22031d9c5e11e974000000006b2bdf0f0000000000000003000001a2a35f559400000000d57269d96250f7496d079be2
e8351236efffe8d39c2e06bfabb1421f17fc671c000000404aedcc9d289d4d6302529f1e46e55fc1847cfcd02f8145d3be52dc2fd7208ade74969ddd3bb4683f
9dcbd1e7919be276b13e4b14c36e3aa83b02854458a0220b0000000159d361aef699a1ca165dfcea7ebdedf8f9889c35cf76b35cfcb173cd72a2d66900000040
252a9e3ab98b3bacb7c7d745ac6e7adf440b096b213202e853332673e22a8b3d5ca4628ad44daaf022878c1cff77136827a6df0473d419ddedb2c21faddbb306
```

| Offset | Size | Field | Value |
|---|---|---|---|
| 0 | 36 | nodeID | `d57269d9…671c` |
| 36 | 8 | slotIndex | 6402721 |
| 44 | 4 | type | 2 |
| 48 | 4 | commit.counter | 1 |
| 52 | 4 | value length | 160 |
| 56 | 32 | txSetHash | `7f8efb84…e974` |
| 88 | 8 | closeTime | 1798037263 |
| 96 | 4 | nUpgrades | 0 |
| 100 | 4 | value type | 3 |
| 104 | 8 | closeTimeMs | 1798037263764 |
| 112 | 36 | proposer nodeID | `d57269d9…671c` |
| 148 | 4 + 64 | value signature | |
| 216 | 4 | nH | 1 |
| 220 | 32 | commitQuorumSetHash | `59d361ae…d669` |
| 252 | 4 + 64 | envelope signature | |

- Envelope signature preimage: `networkID ‖ 00000001 ‖ bytes[0..252)`, 288 bytes, SHA-256 of it `8d6a4907d8b3559c7986376e4391590b8be9f65323eba49f20b994e8cb629e2e` (for checking the preimage only; the signature is over the raw bytes).
- Value signature preimage, 84 bytes:

```
cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd472000000047f8efb8497be2880cc35034926f4b2c0998eced385f78d8f22031d9c
5e11e974000000006b2bdf0f000001a2a35f5594
```

Both signatures verify with node ID `d57269d9…671c`. The value signature fails if `closeTimeMs` is left out.

### 8.2 Quorum set (live, 120 bytes)

SHA-256 = `59d361aef699a1ca165dfcea7ebdedf8f9889c35cf76b35cfcb173cd72a2d669`

```
000000020000000300000000a824cd18bc9d75064d299a5b5baca43bc3aa2f326938153d8c2f9bb5cb6df03300000000b55d10b2bb7d284ed5c03a47a5e1b590
c90f578355471cc4507bbe8204d23c8b00000000d57269d96250f7496d079be2e8351236efffe8d39c2e06bfabb1421f17fc671c00000000
```

### 8.3 Small generalized tx set with both phases, ledger 1021 (912 bytes)

From the testnet archive, written under protocol 24. The wire format is the same in protocol 30. One classic transaction and one Soroban transaction in one stage, one cluster.

SHA-256 = `a15fe381b07b4c8789fa91b9f50d07f509ff2235f4dc5bbda58b3c322f173d66`, equal to `txSetHash` in header 1021.

```
00000001c0c282cd483df074dfe08b325ba92ace13433d86136af0ec4d341101be62f0f700000002000000000000000100000000000000010000000000000064
000000010000000200000000f262d3222003aa8435a32aca27f1428bcecfb986b1466ee8af7758539a0e12ae00000064000003fc000000010000000000000000
0000000100000000000000000000000082b4f47d12ce8a66cbdb1edda88c8af778ddf1b67abada9380ce1a3c90765d210000000005f5e1000000000000000001
9a0e12ae00000040cd2857608901c1d35eee1f5e4e083df5491e5b898c56cc543f12b8ee80326d18afd10d4e56b099ff63d8b99d845d3429a0f76de0d3803cfe
f0953a97cda51f0f000000010000000100000000000000640000000100000001000000010000000200000000fa4b2df48200ca19698a6a674dcbaa38113b7727
b8754a13562a691290284830000101b1000003f50000000100000000000000000000000100000000000000180000000000000001423c2570925026b40b817818
d583d299ca7079ea39f929048d2056aac7eca67700000009696e6372656d656e7400000000000002000000120000000000000000fa4b2df48200ca19698a6a67
4dcbaa38113b7727b8754a13562a691290284830000000030000000300000001000000000000000000000001423c2570925026b40b817818d583d299ca7079ea
39f929048d2056aac7eca67700000009696e6372656d656e7400000000000002000000120000000000000000fa4b2df48200ca19698a6a674dcbaa38113b7727
b8754a13562a6912902848300000000300000003000000000000000100000000000000020000000600000001423c2570925026b40b817818d583d299ca7079ea
39f929048d2056aac7eca677000000140000000100000007a6998d9a9c55cad0cf32fbe7b6d2aabfe5e91c6eb2d7f2ef20a9ce4c0bfb77770000000100000006
00000001423c2570925026b40b817818d583d299ca7079ea39f929048d2056aac7eca6770000001000000001000000020000000f00000007436f756e74657200
000000120000000000000000fa4b2df48200ca19698a6a674dcbaa38113b7727b8754a13562a69129028483000000001000640a3000000000000008800000000
0001014d00000001902848300000004077951d5512c981e9db97646ebba395e8383030a6adf427dbb967f0a524c6b23f076abdd68f6bdd99ae871cd96bde03dc
91671d4982b8d47a5d7094d9d079f00a
```

| Offset | Size | Content |
|---|---|---|
| 0 | 68 | Header of the set and of phase 0: v1, prev hash, 2 phases, phase v0, 1 component, type 0, baseFee present = 100, 1 tx |
| 68 | 196 | Classic envelope (CreateAccount) |
| 264 | 28 | Header of phase 1: v1, baseFee present = 100, 1 stage, 1 cluster, 1 tx |
| 292 | 620 | Soroban envelope (InvokeHostFunction) |

| Transaction | Full hash | Contents hash |
|---|---|---|
| Classic | `98856a79489aa4648dbefae5915caaec6b37aeb5ec1fc7955909def3703ee890` | `44ed1d1303eb3ff84968896043c2c84b66c888c4fa98ff989eb910fc50a307eb` |
| Soroban | `0e32af96d13441468e6db8b50227fedc80cf13f3d10bcaf75f1d633bec86be70` | `fde8dca4c058e3a14d1bea33ecd775841e85985b8cb53c075f65c061b13b4f0d` |

Its `TransactionResultSet`, SHA-256 `ddfd85a2f09b89c8384a17020ea30f8d6f4c98977eb7491279c69197cd92ae5a`, equal to `txSetResultHash` in header 1021. Both transactions succeeded; the contents hashes above appear in it:

```
0000000244ed1d1303eb3ff84968896043c2c84b66c888c4fa98ff989eb910fc50a307eb00000000000000640000000000000001000000000000000000000000
00000000fde8dca4c058e3a14d1bea33ecd775841e85985b8cb53c075f65c061b13b4f0d0000000000006a680000000000000001000000000000001800000000
81ddc2ab255fe11b3dffb3b9c5713d6436e165b8068032f78d96a06149602b2a00000000
```

### 8.4 Smallest found, ledger 65530 (288 bytes, protocol 24)

SHA-256 = `025ad05ae47036696bb61947eb8f9c8a0480d638c6e082526818b49a2742735d`. One classic transaction and an empty Soroban phase. Note `hasBaseFee = 1` with zero stages, which protocol 30 no longer allows.

```
00000001868623377c4124a48475180cf5fd7b2c872e23bf3b6dae3f2bca7e016c8dbdb600000002000000000000000100000000000000010000000000000064
0000000100000002000000005e97a3ac481aa953454d23a23a865d199997c5dc40e603b4e7562a20ecb6cd67000000640000fff3000000050000000000000000
000000010000000000000007000000004656dc1b6f8b57fe33f82a91e4c71317ed9ebca620a700dc4519f7c16a51413b00000002415354524f00000000000000
000000000000000000000001ecb6cd670000004083f1cf1d149f730f5c3d0d51192e40f400e8994f58e735f3ee353457428f6062253a0b63dd49055ba7455cb5
3b568c3463a4fe65ffed08549f49d67bbaed3006000000010000000000000000
```

### 8.5 Header 6402721 (live chain link, 436 bytes)

SHA-256 = `c7c377496211a34bba83bb3481e2c4a896b50304800efae7f0956aced3bfa03e`. This equals `previousLedgerHash` in tx set 6402722, which was received over the overlay. `txSetResultHash` is at offset 196.

```
0000001e61d7edbb1abd0dcc0ee6bb78206ce7414d6466e4d8bba788b2586f6e86c16a1f7f8efb8497be2880cc35034926f4b2c0998eced385f78d8f22031d9c
5e11e974000000006b2bdf0f0000000000000003000001a2a35f559400000000d57269d96250f7496d079be2e8351236efffe8d39c2e06bfabb1421f17fc671c
000000404aedcc9d289d4d6302529f1e46e55fc1847cfcd02f8145d3be52dc2fd7208ade74969ddd3bb4683f9dcbd1e7919be276b13e4b14c36e3aa83b028544
58a0220beec0d2e962d2db244e0311d87b0208c3d8bd49af041ead8e26327e55473fc1d75d68eae0b2b5f161925db929b3ec8ac2aa0f6e93b51a528bafa8a8e0
c1a4a5840061b2a10de0b6b3a7640000000073ef017f68db00000000000000000015b70c00000064004c4b40000000c8122a1a848f87b92efe2ea114a45b033f
f52ead5634e26c3a9b0812b9143a129c1bfd2e0e9798948d990b2f30db349b76644bd3458e2ad70292486466dcb922b9d5d7a4567da8ab8a80295df1bc72ae44
d463358e81b19d660fabaacec5dcbae4d6a02ebdf48301f266aad9789ce3478871267623d5faa90b8f1c962b45ba7f5500000000
```

The tx set for 8.1 (66660 bytes) is too large to include. It is the entry for ledger 6402721 in `transactions-0061b2bf.xdr.gz`, and its SHA-256 is the `txSetHash` in 8.1.

---

## 9. Versions and open points

### v30.0.0 vs master vs the deployed 30.1.0

| Item | v30.0.0 | master | 30.1.0 (live) |
|---|---|---|---|
| `OVERLAY_PROTOCOL_MIN_VERSION` | 42 | 43 | 43 |
| `OVERLAY_PROTOCOL_VERSION` | 43 | 43 | 43 |
| Ed25519 verification of transactions | libsodium, with a switch to dalek | dalek only | unknown |
| SCP, `HerderSCPDriver`, `PendingEnvelopes`, `TxDemandsManager`, `FlowControl`, `Floodgate`, `TxQueueLimiter`, `TransactionUtils` | as described | files identical | consistent with everything observed |
| `HerderImpl`, `TransactionQueue`, `TxSetFrame`, `Peer`, `TCPPeer` | as described | refactors; no change to the rules here was found. The queue is not revalidated while ledgers are still being applied | consistent with everything observed |

30.1.0 matches master on the minimum version, so v30.0.0 is not an exact model of it. The advertised commit is not in either local clone.

`TransactionFrame.cpp`, `FeeBumpTransactionFrame.cpp` and `OperationFrame.cpp` also differ, in how they read ledger state. The checks and their order are the same. Both trees use the same XDR definitions (submodule commit 4f524bb). The live captures decode with them.

### Not verified

- Why a second transaction from the same account is refused just after the ledger holding the first one closes. Observed live: 7 of 8 were refused when offered once, and 0 of 8 when offered again after 600 ms. The likely cause is that the peer has agreed on the ledger but not finished applying it.
- Value types 2 and 4 were never seen live. Their layout comes from the XDR and `HerderSCPDriver.cpp`.
- How competing nominated values are combined was not traced. It does not affect the client.
- The BumpSequence method in 5.2.
- Fee-bump envelopes in a tx set were not checked live. Finding our bytes inside one follows from the XDR.
