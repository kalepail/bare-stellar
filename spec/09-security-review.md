# 09. Adversarial security review

A review of 2026-12-23. The client it attacked has since been changed in many places. The numbers of the findings have gaps where one was about code that is gone. It ran on copies, against fake validators and a fake archive on 127.0.0.1, or called the functions directly. No packet went to a real validator or archive.

Each finding tells the attack on the code of that day, then what prevents it in the code of today, read again on 2026-12-24. File names without a folder are in `src/`.

**Labels.** CONFIRMED: reproduced, with what was run. PLAUSIBLE: reasoned from code. Where a finding has a part inside stellar-core, that part was read in the v30.0.0 source, not run, and the text says so.

## Which findings are fixed

| # | Finding | |
|---|---|---|
| 1 | Forged outcome | Fixed: `read_result` in `store.c` |
| 2 | Forged "included" | Fixed: `look` in `client.c` |
| 3 | Paying twice | Fixed: `prepare` in `client.c`, and the permission's number |
| 4 | One validator stops the client | Fixed: `observe`, `receive`. It can still delay |
| 6 | Contracts expire | Fixed: `pq renew`, and a payment brings back what it needs |
| 7 | Key not saved | Fixed: `new_key` in `run.c` |
| 8 | A peer that hangs up kills the client | Fixed: `sys_send` in `sys.c` |
| 9 | Old votes | Fixed for votes more than an hour from this computer's clock |
| 11 | "Not published yet" for every failed download | Fixed: `fetch_ledger` in `store.c` |
| 16 | The key stays in memory | Fixed: `deliver` in `run.c`, `owner_key` in `pq.c` |
| 17 | A branch on a secret | Fixed: `sc_mul_add` in `curve25519.c` |

**Not covered by this review**, because it is newer: ML-DSA (`mldsa.c`), the parser (`walk.c`), the store and its decompressor (`store.c`, `zstd.c`), the wallet contracts, the token and the wallet page. `pq/liars.c`, `pq/attacks.py`, `tests/ledgers.py` and `tests/timing.py` attack parts of them. On 2026-12-25 AI models reviewed everything again, these parts included. What they could show to do harm is fixed.

## What it taught

- **Search nothing by its bytes.** The two answers the client exists to give, "included" and "succeeded", could both be forged by a stranger with no validator, no broken hash and no broken signature (1 and 2). Results and transactions contain bytes that other people choose. They have to be parsed.
- **Do not leave out the look at the sequence number.** Without it, a retried payment can pay twice (3).
- **Two of three is only worth something if the third cannot get in the way** (4).
- **Honest peers never exercise a security check.** Of 33 deliberate breaks, 25 passed every test there was. Fake validators found 2, 3 and 4.
- The cryptography held up: 62,399 arithmetic checks and 6,750 signature edge cases without a wrong answer.

---

## Findings

### High

#### 1. A stranger can make the outcome say "succeeded" or "failed" at will. CONFIRMED

The archive reader looked for our transaction hash at **every 4-byte offset** of the ledger's results and took the first match. Results also contain bytes chosen by other people. The simplest: a path payment's result holds the destination account ID, and an account ID can be any 32 bytes, including our transaction hash.

**Who:** anyone who sees the transaction before its ledger closes. The overlay floods it to every node.

**How:** one transaction with three operations:

1. create the account whose ID is the victim's transaction hash;
2. pay it XLM by path payment. The client then reads that payment's asset type and amount as "fee charged" and "result code". An amount of 2^32 stroops reads as code 0, success. An amount of 1 stroop reads as code 1, failure;
3. any operation that fails.

The third operation rolls everything back, but a failed transaction keeps the results of the operations that worked. So the attacker pays only the fee, about 300 stroops. They need to hold 430 XLM for a moment to forge a success, or 1 XLM to forge a failure.

| Truth on the ledger | The client printed |
|---|---|
| our payment succeeded | `failed, fee charged 0 stroops, code 1` |
| our payment failed (underfunded) | `succeeded, fee charged 1 stroops, code 0` |
| our transaction is not there at all | `succeeded, fee charged 1 stroops, code 0` |

**What was run:** the client's own look at a result, with only the archive address and port changed. Every hash check passed. The forged results decode as a valid `TransactionResultSet` with the official `stellar xdr decode`.

**What was read, not run:** core does not check that a new account's ID is a real key (`CreateAccountOpFrame.cpp:175`); failed transactions keep operation results (`TransactionFrame.cpp:2430`, `MutableTransactionResult.cpp:155-159`); classic results come before contract results (`TxSetFrame.cpp:2102`). The last one means that, once in the same ledger, **the attack always wins against contract calls**. Against a plain payment the order is effectively random, so the attacker sends several.

**Now:** `read_result` walks the results and compares only the field where a transaction's own hash belongs. A form it does not know makes the answer "unreadable", never "not there". `tests/prooftest.c` has an account named after our hash. Refusing when the hash appears twice would not be enough: in the third row it appears once.

#### 2. A stranger can make the client say "included" when it was not. CONFIRMED

The client searched the transaction set for our envelope as bytes. That is not a full comparison: someone else's transaction can carry our whole envelope as data, for example as a `Bytes` argument to a contract.

**Who:** anyone who sees the transaction. Someone on the network path is best placed, because the overlay is authenticated but **not encrypted**: they can read the transaction, stop it from reaching the validators, and embed it themselves. That is still so.

**Together with finding 1** the whole chain was false. In the run, our payment was in no ledger. The client printed `included in ledger 6402723`, then gave a command to check it that printed `succeeded`.

**Cost:** the user believes a payment or a deployment happened. Whoever is waiting for the money, or for the contract to be secured, does not have it.

**Now:** `find` in `walk.c` parses the set, and ours counts only where a transaction can be, also inside a fee bump. `tests/prooftest.c` and `pq/liars.c` have a copy of ours inside another call. The outcome is then proven from the results as well.

#### 3. Retrying can pay twice. CONFIRMED in the client; the core rule was read

Normally two attempts at one payment use the same sequence number, so at most one can ever apply. The client set `minSeqNum = 0` and used the current ledger number, so a retry got a **higher** number and both were valid. Core accepts any sequence number above the account's (`TransactionFrame.cpp:1599`), so both apply if the first lands first.

It also invited the retry, because it gave up long before the 120-second expiry:

| Message | Given after | Signature still valid for |
|---|---|---|
| `no validator accepted it ..., and the next two ledgers do not contain it` | 2 ledgers, about 10 s | about 110 s |
| `not included in 12 ledgers` | about 60 s | about 60 s |

**What was run:** two payments of 500 XLM in a row against silent validators. Both ended with the first message. The second had the higher sequence number, and both were still valid. A separate run with validators that accepted the payment but never included it gave the second message. The fake ledgers closed faster than real ones, so the times are worked out for 5-second ledgers.

**Who:** someone on the path, or one validator that takes the transaction and says nothing. They keep it, wait for the retry, then submit both in order. Two payments for one, three for two retries. It can also happen with no attacker, when a peer accepts late.

**Now:**
- A transaction is valid only in the window of 8 ledgers it was made for, and "not included" is said only when that window is over.
- Attempts that could still be applied always carry the same number (`prepare`), so at most one can be. Nothing is stored for that. It holds across interrupted runs and several computers.
- What a wallet signs is good without the transaction around it, so there the permission's own number does the work, and `outlast` watches until it has expired.
- **A command repeated more than 30 seconds after its last try is a new one.**

### Medium

#### 4. One of the three validators can stop the client. CONFIRMED

Two of three votes should be enough, so one bad validator should not matter. Two ways it did:

- **Poisoned slots.** A single unconfirmed vote for a higher ledger took over a slot. One validator that signs 64 votes for far-future ledgers fills all 64 slots, and every honest vote is then "too old". Result: 0 of the next 1,000 ledgers became final. With two honest validators running, `pay` ended with `could not learn the current ledger`. The votes are signed, so other peers may pass them on.
- **Stalling.** The client waited up to 30 s for one peer to finish a message, and read nothing else meanwhile. One validator sent 4 bytes and stopped. The transaction was in a ledger 5 seconds later, but `pay` ended after 30 s with `lost sight of consensus`. The caller's own deadline was ignored too: with all three peers stalled, a 3-second wait was still running after 15 s.

**Now:** a vote replaces only the same validator's older ones, and each peer has its own receive buffer. **It can still delay:** up to 10 seconds while connecting (two tries of `HANDSHAKE_MS`, one validator after the other), 5 when sending to it blocks (`SEND_MS`), and 2 for each transaction set it promises and does not send (`PATIENCE_MS`).

#### 6. Contracts stop working after 7 days on testnet. PLAUSIBLE

Every entry lives for the network minimum from its creation: 120,960 ledgers, 7 days, on testnet; 120 days on mainnet (`spec/04` section 2.4). Use does not extend it. After that, core refuses the call (`InvokeHostFunctionOpFrame.cpp:1291`), unless the transaction restores the entry. An expired balance stops the call. It does not read as zero.

**Now:** `pq renew` keeps a wallet for 1 to 180 days, or brings it back (`tx_renew`). A payment that fails because something it needs is archived is sent again in a form that brings it back (`deliver`). For the examples in `pq/examples/` there is no such command. Other tools can extend and restore them.

#### 7. `keygen` can print an address whose key was never saved. CONFIRMED

Write errors were ignored. With writes failing, as on a full disk, it left an empty key file, printed a `G...` address and exited with 0. Money sent there is lost.

**Now:** `new_key` checks the write, reads the file back, and only then prints the address.

#### 8. On Linux, a peer that hangs up kills the client silently. CONFIRMED

macOS sockets set `SO_NOSIGPIPE`. The Linux code used plain `write` and did not block `SIGPIPE`. In an ARM Linux container, the second send to a closed connection ended the process with status 141 and no message. That can happen **after** the transaction has gone to another validator. Validators close connections for ordinary reasons.

**Now:** `sys_send` uses `sendto` with `MSG_NOSIGNAL`. Tried with that function on ARM Linux, not with the whole client.

#### 9. Old votes are accepted. Acceptance CONFIRMED, the attack PLAUSIBLE

Nothing compared a vote's close time with the clock. Two valid votes with a year-old close time, for a ledger 900,000 ahead, were taken as final and moved the client's ledger number there.

Testnet is reset from time to time and starts again from ledger 1 with the same network name. If the validators also keep their keys, votes from an earlier run stay valid, and archives publish them. One bad validator could then pair an honest validator's old vote with its own. Effects:

- A false ledger number and false "not included".
- A sequence number far too high. If that transaction lands, this client cannot use the account until the real ledger catches up: 52 days for 900,000 ledgers. Other tools still can.

Whether testnet's validators kept their keys across a reset was not checked.

**Now:** `observe` refuses votes more than an hour from this computer's clock, and `client_sync` waits for a ledger that has just closed: one that is at most 5 seconds old, or that came long after the one before it. So a clock that is some minutes fast does no harm. One that is half a minute slow stops the client.

### Low

| # | Finding | Label |
|---|---|---|
| 11 | **Every failed download is called "not published yet":** no network, bad DNS, a refused connection. Now only a 404 means that. Anything else is "could not be downloaded", and `pq` exits with 3 either way | CONFIRMED with nothing listening |
| 16 | **The signing keys stay in memory** while network data is parsed: the accounts' and the wallet's, in `pq.c`. No memory bug was found that would expose them. Now a key is read from its file only to sign, and wiped before anything from the network is read. `liars` searches the client's memory for the keys whenever it waits. In a browser, the page itself keeps the secret key. The build still turns stack protection off | PLAUSIBLE |
| 17 | One branch depended on a secret, in `sc_mul_add`. It went the other way about once in 2^60 signatures, so it leaked nothing usable | Read in the machine code |

### Trust that is by design

All three pinned validators belong to one organization, SDF. "2 of 3" protects against a broken machine, not against that organization or whoever breaks into it. Two of those keys can make this client believe anything. That is right for testnet and would not be for mainnet.

---

## What the tests would not notice

On 2026-12-24, 24 security properties of today's `src/` were broken, one at a time, in a copy. Every one then went through `selftest`, `txvectors`, `overlayvectors`, `prooftest`, `mldsatest`, `storetest`, `liars` and `seqtest`. `pq/test.py mutants` breaks 67 more, about paying twice, losing a wallet and leaving keys in memory.

| Area | Broken, and noticed |
|---|---|
| Consensus | votes for different values add up; a threshold of one; vote signatures; old votes; the transaction set's hash, both where it is fetched and where the client looks back; "is it in the set" always yes; expiry announced early; a lost sequence number not noticed; a dropped ledger's transactions treated as included |
| Outcome | header hash; results hash; every failure reported as success |
| Peers | message authentication; message order; peer identity; peer certificate |
| Crypto | S not range-checked; small-order keys; non-canonical points |

| Broken, and not noticed | |
|---|---|
| Small-order R in a signature | Only whoever holds the key can make one |
| Temporary values of a signature not wiped | It changes no output. `liars` looks for the keys themselves, not for these |
| Copy distance not checked while decompressing | Noticed only by `tests/ledgers.py`, with its sanitizers and damaged copies |
| The peer's network name not compared | No harm: its certificate covers the network too |

Table lookups indexed by a secret change no output either. `tests/timing.py` looks for them.

---

## Attacked and not broken

In the reviewed code. `curve25519.c` differs from it only by the fix for 17.

**Consensus**
- One vote is never final. A validator that votes twice for different values counts once. Changed votes are refused.
- 763,043 rounds of damaged votes, values and compressed streams under address and undefined-behavior sanitizers: no crash, no out-of-bounds read, no false finality.
- A peer that sends endless messages, even unauthenticated ones, cannot hold the client past its deadline.

**Network**
- A lying DNS server or an impostor cannot pass the handshake. It would need the pinned validator's key. (Read, not run.)
- Memory use is fixed. No message, file or compressed stream can grow it. Downloads end after 120 s.
- No path was found that sends the signing key or uninitialized memory.
- On macOS, sending to a reset connection fails at once.

**Cryptography**
- 6,750 signature edge cases gave the same answer as both verifiers core has: ed25519-dalek `verify_strict`, which it uses from protocol 25, and libsodium (through PyNaCl 1.6.2), which it used before. They cover S+L, S+8L, small-order and non-canonical keys and points, and torsion added to either side. From reading, dalek may accept a few non-canonical keys that we refuse. Nobody is known to hold a private key for one.
- 62,399 checks of field, scalar, X25519 and hash arithmetic at extreme values against Python and libsodium: no mismatch.
- Machine code for macOS ARM, Linux ARM and Linux x86-64: the secret table lookup reads all 16 entries with masks, and X25519 and scalar reduction branch only on loop counters. (Read.)
- Nonces are derived from the key and message as RFC 8032 requires.

**Transactions**
- Nothing can be replayed after it was included, or after it expires.
- Over-declaring is cheap: unused rent comes back, and the unused instructions cost about 3,000 stroops. A hostile contract can use up at most the 0.5 XLM offered with each call.

---

## Not covered

- Core was read, not run, so findings 1 to 3 were not carried out on a network. The client's half was.
- Timing was judged from machine code, not measured. `tests/timing.py` has since followed the secrets through the compiled ARM program. x86-64, the wallet page in a browser, power, cache and speculative attacks were not considered.
- Damaged input was not sent through the handshake or the DNS parser. Both were read.
- Mainnet rules: quorum sets with several organizations, fee pressure.
