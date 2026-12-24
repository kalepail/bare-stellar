# 09. Adversarial security review

Reviewed 2026-12-23 at commit bc86925 (`src/` and `legacy/lang/` are unchanged since 90bbde8). Everything ran on copies: against fake validators and a fake archive on 127.0.0.1, or by calling the functions directly. No packet went to a real validator or archive. No key file was read.

**Labels.** CONFIRMED: reproduced, with what was run. PLAUSIBLE: reasoned from code. Where a finding has a part inside stellar-core, that part was read in the v30.0.0 source, not run, and the text says so.

## Status

The findings below describe the code as it was reviewed. Since then:

| # | Now |
|---|---|
| 1, 2 | **Fixed.** `walk.c` parses results and transaction sets. Anything it does not know makes the answer "unreadable", never "not there" |
| 3 | **Fixed with sequence numbers, and nothing is stored.** Attempts that could still be applied always carry the same number (`prepare` in `client.c`), so at most one can be. This holds across interrupted runs and several computers. A command repeated after more than 30 seconds is a new one unless it is given the old number with `seq=N` |
| 4 | **Fixed.** Each validator has its own vote slots and its own receive buffer. One that stalls or lies delays the others by at most a few seconds |
| 5 | **Fixed.** Mixing `and` with `or` needs parentheses |
| 6 | **Open.** No extend or restore yet. The lifetime is 7 days on testnet and 120 on mainnet |
| 7, 8 | **Fixed.** The key is read back before its address is shown. Linux sends with `MSG_NOSIGNAL` |
| 9 | **Fixed** for votes more than an hour from this computer's clock |
| 10 | **Partly.** Only real operations match now. A creation that failed still does, and the message says so |
| 11, 12, 15, 17 | **Fixed** |
| 13 | **By design.** The outcome is not known for minutes. The help text and `launch` now say so |
| 14 | **Partly.** `barec` marks functions that write without any `auth`. A missing comparison cannot be detected |
| 16 | **Open** |

**The tests.** The 33 breaks were run again, with five new ones for the fixes. Two of the 38 still pass. The secret-indexed table lookup changes timing and no output. Waiting on a peer that has nothing costs two seconds and no correctness. `pq/liars.c` runs the real client against validators and archives that lie. `legacy/tests/calltest.c` checks what gets signed.

## Short version

- The two answers the client exists to give, "included" and "succeeded", **can both be forged by a stranger** with no validator, no broken hash and no broken signature (findings 1 and 2). The cause is the same in both: searching bytes where the data has to be parsed.
- **Retrying a payment can pay twice** (finding 3). This is a cost of not looking up the sequence number, and the README does not mention it.
- One of the three pinned validators can stop the client completely (finding 4). The design intends to tolerate one.
- The cryptography and the compiler's code generation held up. In 62,399 arithmetic checks, 6,750 signature edge cases and 33,212 contract calls, nothing was wrong.
- The tests would not have caught most of this. Of 33 deliberate breaks in security checks, 25 passed every test.

---

## Findings

### High

#### 1. A stranger can make `bare result` say "succeeded" or "failed" at will. CONFIRMED

`legacy/src/archive.c:61` looks for our transaction hash at **every 4-byte offset** of the ledger's results and takes the first match. Results also contain bytes chosen by other people. The simplest: a path payment's result holds the destination account ID, and an account ID can be any 32 bytes, including our transaction hash.

**Who:** anyone who sees the transaction before its ledger closes. The overlay floods it to every node.

**How:** one transaction with three operations:

1. create the account whose ID is the victim's transaction hash;
2. pay it XLM by path payment. The client then reads that payment's asset type and amount as "fee charged" and "result code". An amount of 2^32 stroops reads as code 0, success. An amount of 1 stroop reads as code 1, failure;
3. any operation that fails.

The third operation rolls everything back, but a failed transaction keeps the results of the operations that worked. So the attacker pays only the fee, about 300 stroops. They need to hold 430 XLM for a moment to forge a success, or 1 XLM to forge a failure.

| Truth on the ledger | `bare result` printed |
|---|---|
| our payment succeeded | `failed, fee charged 0 stroops, code 1` |
| our payment failed (underfunded) | `succeeded, fee charged 1 stroops, code 0` |
| our transaction is not there at all | `succeeded, fee charged 1 stroops, code 0` |

**What was run:** the project's `bare result`, with only the archive address and port changed. Every hash check passed. The forged results decode as a valid `TransactionResultSet` with the official `stellar xdr decode`.

**What was read, not run:** core does not check that a new account's ID is a real key (`CreateAccountOpFrame.cpp:175`); failed transactions keep operation results (`TransactionFrame.cpp:2430`, `MutableTransactionResult.cpp:155-159`); classic results come before contract results (`TxSetFrame.cpp:2102`). The last one means that, once in the same ledger, **the attack always wins against contract calls**. Against a plain payment the order is effectively random, so the attacker sends several.

**Fix:** parse the results. Walk the pairs and compare only the `transactionHash` field. This needs a table of result shapes for each operation type. It also settles finding 2, because a transaction with a result was included. Refusing when the hash appears twice is not enough: in the third row it appears once.

#### 2. A stranger can make the client say "included" when it was not. CONFIRMED

`set_contains` (`src/consensus.c:87-92`) searches the transaction set for our envelope as bytes. Its comment calls that "a full comparison". It is not: someone else's transaction can carry our whole envelope as data, for example as a `Bytes` argument to a contract.

`spec/02` section 4.6 already names this risk. The code, the README ("Know you were included") and the program's output do not.

**Who:** anyone who sees the transaction. Someone on the network path is best placed, because the overlay is authenticated but **not encrypted**: they can read the transaction, stop it from reaching the validators, and embed it themselves.

**Together with finding 1** the whole chain is false. In the run, our payment was in no ledger. The client printed `included in ledger 6402723`, then gave a `bare result` command that printed `succeeded`.

**Cost:** the user believes a payment or a deployment happened. Whoever is waiting for the money, or for the contract to be secured, does not have it.

**Fix:** treat a match in the set as "seen", and prove inclusion from the parsed results. Or parse the set.

#### 3. Retrying can pay twice. CONFIRMED in the client; the core rule was read

Normally two attempts at one payment use the same sequence number, so at most one can ever apply. `bare` sets `minSeqNum = 0` and uses the current ledger number (`src/tx.c:13-16`, `:43`), so a retry gets a **higher** number and both are valid. Core accepts any sequence number above the account's (`TransactionFrame.cpp:1599`), so both apply if the first lands first.

The client also invites the retry. It gives up long before the 120-second expiry:

| Message (`src/client.c:131-134`) | Given after | Signature still valid for |
|---|---|---|
| `no validator accepted it ..., and the next two ledgers do not contain it` | 2 ledgers, about 10 s | about 110 s |
| `not included in 12 ledgers` | about 60 s | about 60 s |

**What was run:** two payments of 500 XLM in a row against silent validators. Both ended with the first message. A separate run with validators that accepted the payment but never included it gave the second message. The fake ledgers closed faster than real ones, so the times in the table are worked out for 5-second ledgers. The second had the higher sequence number, and both were still valid.

**Who:** someone on the path, or one validator that takes the transaction and says nothing. They keep it, wait for the retry, then submit both in order. Two payments for one, three for two retries. It can also happen with no attacker, when a peer accepts late.

**Fix, both parts:**
- Never report "not included" before a ledger closes after `max_time`. The check at `client.c:131` is right. The exits at `:132` and `:134` come too early.
- On a retry within that time, reuse the same sequence number, or resend the same bytes.

### Medium

#### 4. One of the three validators can stop the client. CONFIRMED

Two of three votes should be enough, so one bad validator should not matter. Two ways it does:

- **Poisoned slots.** `observe` lets a single unconfirmed vote for a higher ledger take over a slot (`src/consensus.c:59`, `:75`). One validator that signs 64 votes for far-future ledgers fills all 64 slots, and every honest vote is then "too old". Result: 0 of the next 1,000 ledgers became final. With two honest validators running, `pay` ended with `could not learn the current ledger`. The votes are signed, so other peers may pass them on.
- **Stalling.** `read_frame` waits up to 30 s for one peer to finish a message (`src/overlay.c:6`, `:94-98`), and nothing else is read meanwhile. One validator sent 4 bytes and stopped. The transaction was in a ledger 5 seconds later, but `pay` ended after 30 s with `lost sight of consensus`. The caller's own deadline is ignored too: with all three peers stalled, a 3-second wait was still running after 15 s.

The attacker gains nothing directly, but every failure here leads to finding 3.

**Fix:** let each validator overwrite only its own votes. Read frames in pieces, per peer.

#### 5. `and` and `or` have equal rank, so guards can mean something else. CONFIRMED

`expression` (`legacy/src/lang.c:355-370`) reads `and` and `or` left to right. In C, Rust, Python and JavaScript, `and` binds tighter. The language README does not mention it, and the compiler says nothing.

```
fn drain(by: address) -> u32 {
    auth by
    if paused or by != admin and by != operator { fail 1 }
    ...
```

A reader expects: refuse when paused. The compiler reads `(paused or by != admin) and by != operator`, so the operator is let through. In the real host, after `pause`, the stored operator called `drain` and it ran. With parentheses around the last two comparisons, the same call failed with error 1.

**Fix:** refuse to mix `and` and `or` without parentheses. It is a few lines and removes the question.

#### 6. Contracts stop working after 7 days on testnet, and `bare` cannot revive them. PLAUSIBLE

Every entry lives for the network minimum from its creation: 120,960 ledgers, 7 days, on testnet; 120 days on mainnet (`spec/04` section 2.4). Use does not extend it. After that, core refuses the call (`InvokeHostFunctionOpFrame.cpp:1291`), and `bare` always declares "no archived entries" (`src/tx.c:100`), so it cannot restore them. Balances in a token become unreachable from this client. Other tools can still restore them.

The README says entries expire, but not how soon or that this client is then stuck. One thing is safe: an expired balance stops the call. It does not read as zero.

#### 7. `keygen` can print an address whose key was never saved. CONFIRMED

`put_all` ignores write errors (`src/sys.c:112-115`), and `keygen` does not check (`legacy/src/main.c:95`). With writes failing, as on a full disk, it left an empty key file, printed a `G...` address and exited with 0. Money sent there is lost.

**Fix:** check the write, read the file back, and only then print the address.

#### 8. On Linux, a peer that hangs up kills the client silently. CONFIRMED

macOS sockets set `SO_NOSIGPIPE`. The Linux code uses plain `write` and does not block `SIGPIPE`. In an ARM Linux container, the second send to a closed connection ended the process with status 141 and no message. In `submit` that can happen **after** the transaction has gone to another validator. Validators close connections for ordinary reasons.

**Fix:** `sendto` with `MSG_NOSIGNAL` for sockets.

#### 9. Old votes are accepted. Acceptance CONFIRMED, the attack PLAUSIBLE

Nothing compares a vote's close time with the clock. Two valid votes with a year-old close time, for a ledger 900,000 ahead, were taken as final and moved the client's ledger number there.

Testnet is reset from time to time and starts again from ledger 1 with the same network name. If the validators also keep their keys, votes from an earlier run stay valid, and archives publish them. One bad validator could then pair an honest validator's old vote with its own. Effects:

- A false ledger number and false "not included".
- A sequence number far too high. If that transaction lands, `bare` cannot use the account until the real ledger catches up: 52 days for 900,000 ledgers. Other tools still can.

Also, `client_sync` returns success with an old ledger after 15 s (`src/client.c:59`). Mainnet is not reset, so only that last point applies there.

**Fix:** refuse values whose close time is far from the clock.

### Low

| # | Finding | Label |
|---|---|---|
| 10 | **`await` reports accounts that were not created.** Its 40-byte pattern (`main.c:59-70`) also matches any contract call with that address as an argument, such as `balance(G...)`, and creations that failed | CONFIRMED |
| 11 | **"The archive has not published that ledger yet" covers every download failure:** no network, bad DNS, a refused connection (`main.c:153`) | CONFIRMED with nothing listening |
| 12 | **`invoke` signs a different number than typed.** Values above 32 bits are cut (`main.c:258`, `:265`): `4294967297` is signed as `1`. `call` checks this properly | CONFIRMED |
| 13 | **`launch` and `call` exit with 0 when the transaction failed.** They know only that it was included. `launch` prints `contract C...` even if the upload or creation failed | CONFIRMED in `submit`; exit code read in code |
| 14 | **The language makes the common authorization mistake easy.** `auth admin` is refused, because `auth` takes only a parameter. Authors must write `auth by` and then compare `by` with `admin`. Without the comparison, anyone can call it. Both that and a function moving other people's balances with no `auth` compile without comment | CONFIRMED |
| 15 | **`agree(t, la, operand(..., &lb), lb)`** (`lang.c:301`, `:303`, `:328`, `:342`) reads `lb` in the same call that sets it. C leaves the order open. clang does what is intended; another compiler might not, which would weaken type checks | PLAUSIBLE |
| 16 | **The signing key stays in memory** for the whole session while network data is parsed (`main.c:201`), and the build turns stack protection off. No memory bug was found that would expose it | PLAUSIBLE |
| 17 | **One branch depends on a secret,** against the comment at the top of the file: `carry &&` in `sc_mul_add` (`curve25519.c:343`). It goes the other way about once in 2^60 signatures, so it leaks nothing usable | Read in the machine code |

### Trust that is by design

All three pinned validators belong to one organization, SDF. "2 of 3" protects against a broken machine, not against that organization or whoever breaks into it. Two of those keys can make this client believe anything. That is right for testnet and would not be for mainnet.

---

## What the tests would not notice

Each row breaks one security property in the source. `selftest`, `txvectors` and `overlayvectors` ran on every one, plus `crosscheck.mjs` for crypto changes and `lang.py` for compiler changes. **25 of 33 passed everything.**

| Area | Broken, and still "all passed" |
|---|---|
| Consensus | votes for *different* values add up; transaction set hash not checked; "is it in the set" always yes; empty ledgers treated as full; expiry announced 100 s early |
| Outcome | header hash not checked; results hash not checked; every failure reported as success |
| Peers | message authentication, message order, peer identity, peer certificate: each one removed |
| Signing | signs when someone else's authorization is needed; authorization leaves out the arguments; duplicate footprint keys; writes declared too small |
| Crypto | S not range-checked; small-order keys accepted; non-canonical points accepted; secrets never wiped; table lookup indexed by a secret |
| Compiler | event values lost; unwritten `bool` state reads as true; `amount` map index stored raw |
| Archive | copy distance not checked while decompressing |

Caught: unchecked vote signatures, a threshold of one, mistyped addresses, missing `auth`, negative amounts, a broken `or`, and both ways of hiding things from the plan.

`client.c`, `archive.c`, `inflate.c`, `contract.c` and most of `overlay.c` have **no offline test at all**. They were tried live, against honest peers. Honest peers never exercise a security check.

Most useful additions, in order:

1. A fake validator with keys the test holds. About 100 lines, and it reaches all of `client.c`, `overlay.c` and `consensus.c`. The one built for this review found findings 2, 3 and 4.
2. A results file with a planted hash.
3. Two votes that disagree.
4. Signature edge cases against libsodium.
5. Event contents in `lang.py`.

---

## Attacked and not broken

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
- Machine code for macOS ARM, Linux ARM and Linux x86-64: the secret table lookup reads all 16 entries with masks, and X25519 and scalar reduction branch only on loop counters.
- Nonces are derived from the key and message as RFC 8032 requires.

**Compiler**
- 12,000 random programs, 33,212 calls, against a Python model written from the language README. They cover state, maps, loops, branches, all types, `fail`, and storage across calls. No disagreement. A deliberately broken compiler was caught at once.
- In every successful call, each map entry the host touched was in the compiler's plan, with the right access.
- Declared write sizes equal the real ones, to the byte, for 20 key and value type pairs and for a full 32-value instance.
- Event topics and values are right for every type (by hand).
- State cannot collide: values and maps are stored apart, and each map's number is part of its key.
- Reentrancy: contracts cannot call out. `auth` on a contract address runs that contract's code, but the host refuses calls back in. (Read, not run.)
- `fail` in `init` stops the creation.

**Transactions**
- Nothing can be replayed after it was included, or after it expires.
- `call` works only if the deployed code is exactly what the given source compiles to. Otherwise the footprint does not match.
- The authorization covers exactly one call and nothing below it.
- Over-declaring is cheap: unused rent comes back, and the unused instructions cost about 3,000 stroops. A hostile contract can use up at most the 0.5 XLM offered with each call.

---

## Compared with the alternatives

The right-hand column is general knowledge, not something tested here.

| | bare-stellar today | stellar-sdk or CLI with an RPC server |
|---|---|---|
| Who can lie about the outcome | Anyone who sees the transaction (1, 2) | The RPC operator |
| ...with 1 and 2 fixed | Two of three SDF validators. **Better than trusting one server** | The RPC operator |
| Retrying a payment | Can pay twice (3) | Safe while the same sequence number is used |
| Who sees a transaction early | Anyone on the path | The RPC operator; the path is encrypted |
| Cryptography | New, no outside review. No fault found here | Widely used, reviewed libraries |
| Contract language | Small, hard to get wrong inside its limits, no overflow. Two traps (5, 14) | Larger surface, but audits, linters, reviewed token code, and `admin.require_auth()` |
| Contract lifetime | 7 days on testnet, no restore | Extend and restore are supported |
| Dependencies to trust | clang and this repository | Hundreds of packages |

---

## Not covered

- Core was read, not run, so findings 1 to 3 were not carried out on a network. The client's half was.
- Timing was judged from machine code, not measured. Power, cache and speculative attacks were not considered.
- Damaged input was not sent through the handshake or the DNS parser. Both were read. The compiler was not fuzzed with malformed source; earlier work did that.
- `SIGPIPE` was tested on ARM Linux with the project's `tcp_send`, not with the full client.
- Whether testnet validators kept their keys across resets (finding 9) was not checked.
- `spec/06` and bucket files: nothing in `src/` reads them yet.
- Mainnet rules: quorum sets with several organizations, fee pressure.
- The contents of `keys/`, by instruction.
