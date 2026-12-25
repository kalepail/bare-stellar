# Feasibility: your own Stellar core, your own contract language

Measured on 2026-12-23 against `reference/stellar-core` v30.0.0 (commit 0e49751), `reference/henyey`, `reference/stellar-overlay` and `reference/sorolang` (commit 1d7b383). T0 and T1 are built: they are the client in `src/`, and it runs on testnet. T1.5, T2 and T3 are judged from source code and from what others published. None of them was tried.

Labels: **[M]** measured or read directly from a source. **[C]** claimed by a project about itself. **[J]** my judgment.

## Answer

"From nothing" is taken literally: no SDF crates, no wasm engine, no crypto library.

| Tier | Verdict [J] | Reference code that covers it [M] | What decides it |
|---|---|---|---|
| T0 submit-only peer | **Yes. Built here**, and by others before. | Library of 567 lines that borrows XDR and crypto. The matching slice of core is 4,382 lines. | Byte-exact handshake and flow control. |
| T1 observing light client | **Yes. Built here.** | At most 28,901 lines of core, most of which a light client can skip. | Following the hash chain correctly, and choosing whom to trust. |
| T2 replaying full node | **Shown once, with SDF's host, wasm engine and XDR reused. From nothing: no precedent found.** Possible for a frozen protocol; I would not plan on keeping it current. | 79,315 lines of core, plus 33,228 of Soroban host, 46,022 of wasm engine and parsers, and at least nine crypto crates. | Bit-exact metering and results, then a new protocol roughly every two months. |
| T3 validator | **Code: a modest step past T2. Being useful on mainnet: no.** Fine on a private network. | About 14,530 more lines. | Trust, uptime, and security releases whose source is public only when they activate. |
| Contract language | **Yes.** Two were built here and are retired. | A complete contract emitter is 39 lines (Soro's `src/backend/constant.rs`). Soro's whole compile path is 13,976. | Targeting Soroban wasm. Nothing lower exists. |

Three findings carry most of the weight:

1. **The one independent full node did work.** henyey replayed 1,840,000 consecutive mainnet ledgers with zero mismatches in its final log, and later ran as a mainnet validator. It reused SDF's Soroban host, wasmi and XDR crates to do it.
2. **It fell off at the next protocol.** It supports protocols 24 to 27. Its daily mainnet check went red on the first run after Protocol 28 activated, and the project is now marked deprecated.
3. **An outsider cannot always prepare for an upgrade.** Protocol 29 changed DEX rounding and other rules without a CAP. Its source was released on GitHub 22 minutes after mainnet activated it.

There is also a useful stop between T1 and T2, called T1.5 below: keep the full state and check its hash every ledger, without executing transactions.

## How sizes were measured

Lines are non-blank and non-comment, excluding tests, test-only modules and vendored code. A second counter agreed within 0.2% on henyey (145,924 against 145,753). [M]

Core's own C++, Rust glue and XDR schemas total 135,809 lines. That includes 10,549 lines that are mostly a data table for one Protocol 23 incident (`src/ledger/P23HotArchiveBug*`), leaving 125,260. The simulation and test directories are not in that total. The tests are another 139,559 raw lines of C++. [M]

Tier figures are whole-directory sums or named file groups, so they are upper bounds on what a tier needs. They describe the reference, not what you would write. [J]

## T0: submit-only peer

**Must implement**
- XDR for the overlay messages and transaction envelopes.
- The authenticated handshake: X25519 key agreement, HKDF and HMAC-SHA-256, an Ed25519-signed certificate.
- Per-message MAC and sequence numbers, and flow control.
- Transaction hashing and Ed25519 signing.
- Sending the transaction. A direct push is enough, because a peer does not check that it asked for it ([spec/02](02-overlay-transactions.md), section 1.3).

**Can skip:** SCP, tx sets, ledger state, archives, surveys, flooding by advert and demand, peer discovery beyond a fixed list.

**Size [M]**

| Component | Lines |
|---|---|
| `stellar-overlay` library | 567 (1,216 with its two command-line tools) |
| Core overlay slice: auth, framing, peer, flow control | 4,382 |
| Core XDR schemas, all of them | 3,727 |
| Core `src/crypto` | 1,948 |

The library's count is low because it depends on `stellar-xdr`, `ed25519-dalek`, `x25519-dalek`, `sha2`, `hmac` and `tokio` (`stellar-overlay/stellar-overlay/Cargo.toml:7-16`). In freestanding C those become your code. The files in `src/` that do T0 are about 1,300 lines, crypto included.

**Hazards**
- A wrong byte in the handshake gives a dropped connection and little explanation.
- Overlay versions move with core releases, so the accepted range needs upkeep.
- A submit-only peer can learn that a validator queued its transaction, but not what became of it. Confirming inclusion needs T1 or somebody else's API.

**Evidence it can be done [M]:** `src/overlay.c` does it on testnet. `stellar-overlay` exists to do this too, but announces overlay version 38, which testnet no longer accepts. Independent handshakes also exist in Go ([tinco/stellar-core-go](https://github.com/tinco/stellar-core-go)), TypeScript ([stellarbeat/js-stellar-node-connector](https://github.com/stellarbeat/js-stellar-node-connector)) and Rust ([astroband/astrocore](https://github.com/astroband/astrocore)).

## T1: observing light client

**Must implement, beyond T0**
- Verify SCP envelope signatures (`src/herder/HerderImpl.cpp:2880-2903`).
- Decide whether your own quorum set is satisfied by nodes that externalized the same value (`src/scp/LocalNode.cpp:93-122`).
- Fetch and hash transaction sets.
- Link headers. To know ledger state as well, check archive buckets against the header.

**The chain to follow.** SCP agrees on a value: tx set hash, close time, upgrades. It does not agree on the resulting header. The header is committed one ledger later:

1. Slot N externalizes a value containing a tx set hash.
2. That tx set contains `previousLedgerHash`, the hash of header N-1 (`Stellar-ledger.x:246-250`).
3. When the network agrees on an empty tx set, the value carries that hash directly (`src/herder/HerderSCPDriver.cpp:728-758`).
4. Header N-1 contains `txSetResultHash` and `bucketListHash` (`Stellar-ledger.x:105-106`).

So a proof about ledger N-1 waits for slot N.

**Can skip:** voting, nomination, building tx sets, applying transactions, any wasm. A client that only listens needs the quorum check (685 lines) and not the voting code (3,466). [M]

**Size [M]:** overlay slice 4,382; quorum check 685; `history` 2,549; `historywork` 2,804; `catchup` 3,901; `bucket` 8,905; `crypto` 1,948; XDR schemas 3,727. Total 28,901. Reading and hashing buckets is a small part of `bucket`, and publishing is not needed at all. The files in `src/` that do T0 and T1, without buckets, are about 2,100 lines.

**Hazards**
- **Trust is an input.** The protocol does not tell you which quorum set to use. A poor choice verifies perfectly and proves nothing.
- **There are no small state proofs.** A bucket is hashed as a whole file (`src/historywork/VerifyBucketWork.cpp:74-99`), so proving one entry means hashing its bucket. Proving it is current means also checking every newer bucket.
- **Archives lag.** They publish every 64 ledgers, about five minutes (`docs/history.md`, "Checkpointing"). For results there is a faster public source, one file per ledger, which can be checked along the same chain ([spec/18](18-what-a-ledger-did.md)).
- **Value formats change.** The empty-tx-set form came with Protocol 28 and the millisecond forms with Protocol 30.

**Evidence it can be done [M]:** `src/consensus.c`, `src/client.c` and `src/store.c` do it on testnet, from the votes to the result of a transaction. What it takes to read ledger state is in [spec/06](06-ledger-state-from-archives.md), and other programs that check parts of the chain are in [spec/07](07-prior-art-clients.md).

## T1.5: hold state, verify the hash, execute nothing [J]

Take each ledger's entry changes from somebody else's `LedgerCloseMeta`, apply them to your own bucket list, and compare your `bucketListHash` with the consensus-backed header. A wrong or dishonest feed fails the comparison.

This gives full verified state with no transaction logic, no Soroban host and no metering of contract calls. It is not free, because some writes are missing from the feed:

- Eviction runs after transactions, and its new scan position is written to a config entry (`src/bucket/BucketManager.cpp:1290`). `LedgerCloseMetaV2` lists the evicted keys but not that position (`Stellar-ledger.x:668-693`).
- The state-size window is sampled into another config entry (`src/ledger/NetworkConfig.cpp:2492-2534`). The feed reports only the window's average (`src/ledger/LedgerCloseMetaFrame.cpp:190-199`). The raw sample depends on the modelled in-memory size of each contract module (`src/ledger/LedgerTypeUtils.cpp:66-91`).

You would therefore reproduce the eviction scan and the module-size formula. Whether every other write appears in the feed was not checked. Test that first, offline, before building on this idea.

## T2: replaying full node

### What must be implemented

- All 27 operation types, including offers, path payments, liquidity pools, claimable balances, sponsorship and the three Soroban operations.
- Fee charging, sequence numbers, signature checks, fee bumps and Soroban refunds, in core's exact order.
- The live bucket list and the hot archive, with merges, spills and eviction.
- The Soroban host: 202 functions in 11 modules (`soroban-env-common/env.json`), the built-in asset contract, authorization, storage, budget.
- A wasm engine whose fuel accounting equals wasmi's.
- Network configuration entries and protocol upgrades.
- Catchup from archives.

### What can be skipped

- **SCP voting, the transaction queue, tx set building, history publishing.** Those are T3.
- **Running in parallel.** Parallel apply is a performance feature. Sequential execution is allowed, but the stage and cluster structure still decides order and some fees, so its semantics must be kept.
- **Transaction meta and diagnostic events.** Neither is hashed into the header. They matter only if you serve Horizon or RPC.
- **SQL, metrics, admin HTTP, invariants.** Invariants are worth having as tests.
- **Old protocols, if you start from a recent checkpoint.** See below.

### Historical protocol versions

Core carries ten builds of the host, p21 to p30 (`src/rust/src/soroban_proto_all.rs:180-1824`). Outside tests it calls protocol-version gates 348 times. Of the 239 calls with a numeric version, 165 concern Protocol 20 or earlier. [M]

- **Start at a checkpoint after Protocol 30 activated** (ledger 65,633,432, 2026-11-23): you need Protocol 30 apply rules and then each later upgrade. All older apply rules and nine host builds drop out. [J]
- **You still need old data shapes.** Entries written years ago sit in today's buckets unchanged, so every historical entry extension must decode and re-encode exactly. The hot archive, from Protocol 23, is part of current state.
- **Replaying from genesis** needs everything, including special cases for specific mainnet incidents. henyey did not attempt it and starts at Protocol 24.

### Size [M]

| Component | Lines |
|---|---|
| Core `transactions` | 21,064 |
| Core `ledger`, without the P23 data table | 17,118 |
| Core `bucket` | 8,905 |
| Core `catchup`, `history`, `historywork` | 9,254 |
| Tx set code, overlay slice, quorum check, upgrades | 10,743 |
| XDR schemas, crypto, database, work queue, Rust glue | 12,231 |
| **Core slice for T2** | **79,315** |
| Soroban host p30 with its common and macro crates | 33,228 |
| wasmi (13,046), its core and arena crates (2,574), two wasm parsers (30,402) | 46,022 |
| Nine crypto crates measured | 45,828 |

Notes on the last rows:
- The parsers and crypto crates are general-purpose, so a purpose-built version would be much smaller. `curve25519-dalek` alone is 23,252 lines. [J]
- The crypto count is incomplete. I did not measure BN254, SHA-3 and some smaller crates.
- A complete host needs Ed25519, secp256k1 and secp256r1, BLS12-381, BN254, Poseidon, Keccak, and ML-DSA (`soroban-env-host/src/host.rs:3495-3523`).
- Generated `stellar-xdr` Rust is 91,269 lines, produced from 3,727 lines of schema. Write a generator.

For comparison, henyey is 145,924 lines of its own code while reusing the host, wasmi and XDR. [M]

### What must match bit for bit

Paths are under `reference/stellar-core/src`. Host paths are under `rust/soroban/p30/soroban-env-host/src`. A node forks when any header field differs. The two that absorb most mistakes are `txSetResultHash` and `bucketListHash`.

**Results and errors**

| Behavior | Where |
|---|---|
| Every result code and every `feeCharged` is hashed into the header | `ledger/LedgerManagerImpl.cpp:1884` |
| A Soroban success is the hash of its return value and contract events | `transactions/InvokeHostFunctionOpFrame.cpp:979` |
| Which failure is reported: over CPU, over memory, trapped, refundable fee too small, archived entry (two places) | same file, `:743`, `:753`, `:757`, `:923`, `:1121`, `:1291` |
| Host error codes, because a contract can catch and store them through `try_call` | `host.rs:2515-2553`, `host/error.rs:148` |
| Ed25519 acceptance of odd signatures; Protocol 25 switched verifiers | `crypto/SecretKey.cpp:472-489` |

**Metering**

| Behavior | Where |
|---|---|
| Linear cost model: saturating multiply by input then iterations, one floor shift by 7 at the end | `budget/model.rs:41`, `:116-133` |
| Calibrated fuel weights: base 1, entity 3, load 2, store 1, call 67 | `budget/wasmi_helper.rs:126-132` |
| Fuel is assigned per basic block during wasmi's translation to its own IR, including locals and drop/keep costs | `soroban-wasmi` 0.31.1-soroban.29.0.0, `src/engine/func_builder/translator.rs:145-245`, `src/engine/config.rs:140-162` |
| XDR output is charged on every internal `write()` call, so the serializer's call pattern is part of consensus | `host/metered_xdr.rs:16-25`, `:58-73` |
| Linear memory is refunded to the budget when a frame ends | `host/frame.rs:285-286` |
| 95 cost types; a missing one changes module size, then state size, then rent | `Stellar-contract-config-setting.x`, `ContractCostType` |

The fuel and `write()` rows are what make a from-nothing host hard. Counting wasm instructions correctly is not enough. You must reproduce the accounting of one specific translator and one specific serializer.

**Fees**

| Behavior | Where |
|---|---|
| Refundable fee: rent first, then events, with separate failure points | `transactions/MutableTransactionResult.cpp:50-75` |
| Refund on fee bumps, with different rules before Protocols 21 and 25 | same file, `:425-443` |
| Read-only TTL extensions in parallel clusters are merged late, and the result is visible in fees | `transactions/ParallelApplyUtils.cpp:28-107` |

**Order**

| Behavior | Where |
|---|---|
| Apply order: sort by tx hash XOR set hash, then stages and clusters | `herder/TxSetFrame.cpp:199-212`, `:356`, `:406-428` |
| Per-transaction and per-operation PRNG seeds | `ledger/LedgerManagerImpl.cpp:3087-3100`, `transactions/TransactionFrame.cpp:2349-2353` |
| Offer order, crossing limit of 1,000, and exchange rounding | `ledger/LedgerTxn.h:301`, `transactions/TransactionUtils.cpp:37`, `transactions/OfferExchange.cpp:180-271`, `:587` |

**State**

| Behavior | Where |
|---|---|
| Entry order inside a bucket: metadata first, then type, then key fields | `bucket/LedgerCmp.h:59`, `:141` |
| Merge rules for created, updated and deleted entries | `bucket/LiveBucket.cpp:269-310` |
| Level hash, list hash and spill schedule | `bucket/BucketListBase.cpp:36-43`, `:507-532` |
| Live and hot-archive hashes combined into the header; skip list | `bucket/BucketManager.cpp:1106-1133`, `:1295-1316` |
| Eviction scan, whose position is a **byte offset into a bucket file** stored in ledger state | `bucket/BucketManager.cpp:1181-1290`, `Stellar-contract-config-setting.x:353-357` |
| The state size sample is taken before the ledger's own changes are flushed | `ledger/LedgerManagerImpl.cpp:3315-3322` |

### Evidence: henyey

[henyey](https://github.com/stellar-experimental/henyey) calls itself "an educational experiment and not production-grade software" (`README.md:12`).

**What it reuses [M].** `stellar-xdr` 27.0.0 and SDF's `soroban-env-host` at four pinned revisions, p24 to p27 (`Cargo.toml:38-49`). The host brings wasmi with it. It wrote its own overlay, SCP, herder, ledger, bucket list, classic transactions and history.

**How much work it was [M].** 4,083 commits between 2025-12-31 and 2026-09-23, with 1,316 in April 2026 alone. Its issue text and commit trailers show heavy use of coding agents. 668 issues have "audit" in the title.

**How complete it is [C].** Its parity files report transactions 97%, SCP 96%, ledger 94%, overlay 90%, bucket 84%, herder 79%, history 79% and app 70%. Parallel execution is missing or partial.

**Did it keep up? Yes, for a while.**
- Its replay log lists ledgers 59,501,312 to 61,341,311 as clean, after fixes along the way (`docs/archive/SWEEP_STATUS.md`). [C]
- A daily check of about 1,000 mainnet ledgers passed every day from 2026-05-27 to 2026-09-16, except on 07-22 and 08-06. By the project's own arithmetic it covered about 6.6% of ledgers. [M for run status, C for coverage]
- Its mainnet validator ran 310.7 hours without a restart, ending 2026-08-22 ([#3905](https://github.com/stellar-experimental/henyey/issues/3905)). [C]
- A test network of two core nodes and one henyey node passed under load on Protocol 27 ([#3552](https://github.com/stellar-experimental/henyey/issues/3552)). [C]

**Then it stopped.**
- It rejects protocols above 27 (`crates/common/src/protocol.rs:137`, `crates/ledger/src/manager.rs:2629-2643`). [M]
- The last green mainnet check began 2026-09-16 06:15 UTC. Protocol 28 took effect at 17:00 UTC that day, with ledger 64,458,446. The next check, 2026-09-17 06:16 UTC, was red, as were the six after it. [M]
- The run logs have expired, so I infer the cause from the version limit and the timing. [J]
- [PR #3942](https://github.com/stellar-experimental/henyey/pull/3942) then marked it deprecated and says the validator was turned off. [M]

**What forked it.** These are the best available field data on where a careful port goes wrong. [C]

| Symptom | Cause | Source |
|---|---|---|
| Call succeeded, network said resource limit exceeded | Skipped the charge for decoding footprint entries | commit `6b6686dc` |
| Same symptom, different ledger | Charged XDR output once in total instead of once per `write()` | commit `55bd4200` |
| Wrong bucket hash on mainnet | Used 85 cost types where Protocol 26 has 86, giving a wrong module size and state-size window | [#2462](https://github.com/stellar-experimental/henyey/issues/2462) |
| Wrong bucket hash | Hot-archive merge read entries in a different order from the one hashed | commit `1d6bba00` |
| Success where the network trapped | A deletion in one parallel stage was not visible to the next | `SWEEP_STATUS.md`, VE-11 |
| Valid payment rejected | One-time signer removed before the signature check | `SWEEP_STATUS.md`, VE-07 |
| Result hash differs, state matches | Path payment crossed one offer too many; three root-cause attempts failed | [#3730](https://github.com/stellar-experimental/henyey/issues/3730), open |
| One bucket record 36 bytes short | Fault in live recovery; offline replay of the same ledgers is clean | [#3907](https://github.com/stellar-experimental/henyey/issues/3907), open |

The first two happened when henyey bypassed part of SDF's host for speed. A from-nothing host would face that class of error everywhere, not in two places. [J]

**A useful by-product.** [stellar-spec](https://github.com/stellar-experimental/stellar-spec) holds seven written specifications, about 560 KB, of consensus-visible behavior at Protocol 27. It excludes the Soroban host and wasm execution, which is the hardest part, and it is three protocols behind. [M]

### Keeping up

Mainnet activated eight protocols between 2025-09-03 and 2026-11-23: P23 through P30 ([software versions](https://developers.stellar.org/docs/networks/software-versions), [2026 upgrade list](https://whalehub.io/blog/stellar-protocol-upgrades-2026)). [M]

- **Protocol 29 was a security release without CAPs.** It changed DEX rounding, the pool-hop limit and the maximum message size.
- Its first public source tag, `v29.0.0-internal`, is a commit dated 2026-09-15 that was published on GitHub on 2026-10-01 at 17:22 UTC. Mainnet's first Protocol 29 ledger, 64,717,645, had closed at 17:00 UTC. The commit cites pull request numbers that do not match the public repository, which suggests private development. [M for dates, J for the inference]
- Behavior also changes inside a protocol. The security notes for v25.2.2-external list "Divergence from pool-share revocation order". v26.0.1 blocked `ed25519SignedPayload` signatures, and v26.1.0 replaced the block with a cap (`docs/software/security-protocol-release-notes.md`). [M]

An independent node could not have had Protocol 29's rules in advance. It would have halted or forked that day, however good its code was. [J]

## T3: consensus-participating validator

**Must implement, beyond T2 [M]**

| Component | Lines |
|---|---|
| SCP nomination and ballot voting | 3,466 |
| SCP driver: value validation, combining candidates, timers | 1,872 |
| Herder: envelope handling, pending fetches | 3,681 |
| Transaction queue and limits | 1,661 |
| History publishing | 1,119 (already inside the T2 history count) |
| Quorum intersection check, optional | 850 |
| Configuration, including quorum generation | 3,000 |
| **Total** | **15,649**, of which 14,530 are not in T2 |

Tx set building shares its 4,152 lines with the validation T2 already needs.

**Can skip:** the quorum intersection checker, surveys and most admin commands. They help operators and do not affect agreement.

**Hazards**
- **Equivocation after a restart.** SCP state must be saved before a vote is sent, or a restarted node can contradict itself.
- **Accepting or proposing the wrong value.** A validator that rejects a valid tx set drops out. One that accepts an invalid set can help stall the quorum.
- **Liveness.** Correct code still has to finish every ledger on time. henyey's record includes a full disk that took it offline for 8 days 10 hours ([#3797](https://github.com/stellar-experimental/henyey/issues/3797)) and stalls near checkpoints ([#3902](https://github.com/stellar-experimental/henyey/issues/3902)). [C]

**What it takes to be trusted**
- Anyone can run a validator that votes. It affects the network only if others put it in their quorum sets.
- The [Tier 1 requirements](https://developers.stellar.org/docs/validators/tier-1-orgs) ask for three dispersed full validators, each with its own archive, and at least 99.9% uptime. Existing Tier 1 organizations each decide for themselves whether to add you. [M]
- The same page expects Stellar Core installed from SDF's published packages. As written, your own core does not qualify. [M]
- Core's configuration enforces part of this: high-quality validators must have an archive and at least three nodes per organization (`main/Config.cpp:802-812`, `:2707-2716`). [M]

**Evidence:** henyey shows the code can be written. I found no evidence either way that another organization ever put its validator in a quorum set. In a talk of February 2026 Tomer Weller, whose account has most of henyey's commits, called their Rust port of core only a proof of concept. The note about it does not name henyey ([secondary note](https://lumenloop.com/knowledge/sdf-rewrote-ruby-xdr-code-generator-rust-called-rust-port-AaKHCoy3cTmHhCUg6DAhlA)).

## Other independent implementations

| Project | Language | How far it got |
|---|---|---|
| [henyey](https://github.com/stellar-experimental/henyey) | Rust | Full node and validator, Protocols 24 to 27, on SDF's host. Deprecated. |
| [astrocore](https://github.com/astroband/astrocore) | Rust, 2019 | Connect, authenticate, listen. |
| [stellar-core-go](https://github.com/tinco/stellar-core-go) | Go, 2018-19 | Handshake. |
| [js-stellar-node-connector](https://github.com/stellarbeat/js-stellar-node-connector) | TypeScript | Handshake and crawling. Archived. |
| [bobg/scp](https://github.com/bobg/scp) | Go, 2018-20 | SCP only. |
| [stellar-overlay](https://github.com/stellar-experimental/stellar-overlay) | Rust | T0. |

I searched GitHub and the web and found no other full node. That is a good search, not proof of absence. Clients that are not nodes are in [spec/07](07-prior-art-clients.md).

## The contract language

**Is there anything beneath wasm? No.** You can upload only wasm (`Stellar-transaction.x:475-481`). The host translates it into wasmi's internal IR, but that IR never appears in a transaction or in ledger state. Wasm bytes are the lowest level you can write. [M]

The contracts in [`pq/`](../pq/) and [`token/`](../token/) are written in wasm's own text and assembled by `wat2wasm`. Two languages whose compilers emit the bytes themselves are in [`legacy/`](../legacy/README.md). What a valid module needs is in [spec/05](05-wasm-contract-abi.md), and languages by others, Soro among them, are in [spec/08](08-prior-art-languages.md).

A language bug loses the money in contracts compiled with it, but it cannot fork you from the network. That is why this is much safer ground than T2. [J]

## Recommendation [J]

T0 and T1 are done. For what is left:

1. Test T1.5 offline on archived ledgers. If the missing writes can be reproduced, it gives verified full state without T2's cost.
2. Treat T2 as a study project pinned to one protocol, checked against archived ledgers. If you want it to follow mainnet, reuse SDF's host, and expect to stop at each upgrade until your code catches up.
3. Run T3 only on a private network.

## What I could not establish

- Host sizes for p21 to p29. Those submodules are not checked out; only p30 was measured.
- The log-level cause of henyey's failures after 2026-09-16, because the logs have expired.
- Whether `LedgerCloseMeta` contains every write except the two named under T1.5.
- Whether any other organization trusted henyey's validator.
