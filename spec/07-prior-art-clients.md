# 07. Prior art: other clients below RPC and Horizon

Surveyed 2026-12-23, checked against the sources again on 2026-12-24. Every statement about another project holds for the commit or version named with it. `00-feasibility.md` covers henyey, astrocore, stellar-core-go and bobg/scp.

**Labels.** [read] = I read it in the code or got it from a command. [claimed] = the project says so. [J] = my judgment. Nothing from these projects was built or run, no peer was contacted, no transaction was sent.

**Paths.** `EXT` and `IPSA` are defined where they are first used. `core` = `reference/stellar-core` (v30.0.0), `master` = `reference/stellar-core-master` (c4e35bf, 2026-12-16).

---

## 0. Short version

1. **Our result proof is not unique.** Two Rust projects from autumn 2026, Externalize and ipsa, do the same chain: validator signatures on ledgers N and N+1, N+1's transaction set, header N, results. Both work on mainnet data, and ipsa also proves the state of one contract. We do neither. [read]
2. **Nobody else I found does the whole loop.** They read archives, so they learn about a ledger after it is published, up to about six minutes later. I found one other tool that submits over the overlay. Submitting, seeing the inclusion live from pinned validators, and proving the outcome seconds later is something I found only in ours. [read]
3. **Most overlay clients have fallen behind.** Testnet needs overlay version 43. Of the six I checked, one has defaults that pass. [read]
4. **The overlay we speak may be replaced.** Core has an active prototype using QUIC and libp2p, with a different way of sending transactions. Its README intends it to be "productionizable" within the next year. It is not merged and has no release date. [read]
5. **The SCP signature format may change too.** Core developers have opened a discussion on post-quantum validator signatures. No CAP yet. [read]

What survives both changes is the proof logic. What does not is `overlay.c`. [J]

---

## 1. Comparison

Lines are non-blank, non-comment, without tests, counted with one script. It gives 1,216 for `stellar-overlay`, the same as `00-feasibility.md`. Dependencies are packages in the lockfile, so they include development and tool dependencies.

| Project | What it does | Needs core or RPC | Checks | Takes on trust | Deps | Lines | Overlay version, accepted by testnet? | Last commit | License |
|---|---|---|---|---|---|---|---|---|---|
| **bare-stellar** (ours, `src/` and `pq/pq.c`) | Submit, live inclusion, proven outcome | No. The outcome is in a public file | Peer identity, SCP signatures, tx set, header, results, events | 3 pinned testnet keys, 2 of 3 | 0 | 2,749 | 43, yes (run, see spec/01) | 2026-12-24 | Apache-2.0 |
| **Externalize** | Verifies proof bundles. A separate Go tool builds them | Verifier no. Builder uses an archive, plus RPC for return values and events | SCP signatures, nested quorum, tx set, header, results, return value, events, ancestors | Pinned set: mainnet 7 of 10 orgs, testnet 2 of 3 | 206 (builder 18) | 1,563 (builder 1,633) | Does not use the overlay | 2026-12-15 | Apache-2.0 |
| **ipsa verifier** | `no_std` library, plus archive fetcher and CLI | No, archives | SCP signatures, quorum, header, results, one contract's state root | Pinned quorum set with a fingerprint | 43 (CLI 208) | 2,016 (tools 5,520) | Does not use the overlay | 2026-12-14 (crate 3.0.0) | Apache-2.0 |
| **stellar-overlay** | Submit a tx, list peers | No | MAC, tx set hash | The peer it connects to | 121 | 1,216 | 38/35, **no** | 2025-12-17 | Apache-2.0 |
| **js-stellar-node-connector** (yousifyou fork) | Overlay library | No | Peer certificate, MAC. SCP signature check available | Caller decides | 602 | 2,084 | 43/42, passes the check, not run | 2026-10-30 | MIT |
| **OBSRVR Radar** (withObsrvr/stellarbeat) | Network crawler and site | No for crawling | Peer certificate, MAC, SCP signatures | Configured quorum set | 1,094 | 2,175 + 2,646 crawler | 41/40 in deploy defaults, **no** | 2026-11-30 | MIT |
| **StellarAtlas** | Crawler, archive checker, explorer | Crawling no. Explorer needs ledger metadata, which core produces [J] | As above | Configured quorum set | 1,505 | 2,059 + 2,630 crawler | 17/16, 33/27 and 41/38 in defaults, **no** | 2026-12-24, changes daily | MIT |
| **Pendulum spacewalk** | Bridge that checks Stellar consensus on another chain | Vault also uses Horizon | SCP signatures, more than 2/3 of orgs, tx in set | Validator list set by governance | 1,156 | 1,813 relay + 1,177 on-chain | 39/36, **no** | 2026-03-19 | Apache-2.0 |
| **rs-stellar-archivist** (official) | Scan, mirror, repair archives | No | Header, tx set, result and bucket file hashes, header chain | **No signatures. Buckets are not compared with the header's bucket list hash** | 384 | 5,925 | Does not use the overlay | 2026-11-12 | Apache-2.0 |

`henyey` (149,214 lines, last commit 2026-09-23, Apache-2.0, deprecated) is covered in `00-feasibility.md`. It supports protocols 24 to 27, so it cannot follow today's network.

"Accepted" is judged from the rule in core: a peer is dropped if its version is below the minimum, or its own minimum is above ours (`core/src/overlay/Peer.cpp:1896-1908`). Testnet's minimum was 43 when we ran against it (`spec/01-overlay-wire.md:26`). A rejected client still receives the peer's HELLO first (`spec/01`, line 402), so an outdated crawler can list nodes but gets no consensus messages. A deployment may override the defaults I read.

---

## 2. Closest to ours

### Externalize

`EXT` = [Externalize-Labs/externalize](https://github.com/Externalize-Labs/externalize) at 42dcbf9, `EXT/core` = `crates/externalize-core/src`. Builder: [externalize-node](https://github.com/Externalize-Labs/externalize-node) at 7b57547. First commit October 2026, 98 commits, release v0.3.0 on 2026-11-08. [read]

**What it checks.** [read]
- Signature over `networkID | ENVELOPE_TYPE_SCP | statement` (`EXT/core/scp.rs:17-30`).
- Its own quorum set, nested to 4 levels (`EXT/core/quorum.rs`). Mainnet: 7 of 10 organizations, 2 of 3 validators in each (`trust/public.toml:10-15`).
- Slot N signs only `scpValue`. The rest of header N is tied down through slot N+1's transaction set (`EXT/core/certificate.rs:85-118`). That is our `anchor` in `src/client.c`.
- Results against `txSetResultHash`, then the return value and events against the call's success hash (`EXT/core/inclusion.rs:18`, `:148`).
- A trusted validator signing two different values rejects the bundle (`certificate.rs:152`). We ignore the odd vote and wait for two that agree.

**The easiest error in this design.** Versions 0.1 to 0.2 certified headers from slot N's signatures alone. Its changelog says every result, return value and event was forgeable until 0.3.0 (`CHANGELOG.md:9-23`).

**What it cannot do.**
- Ledgers not yet in an archive: "a live overlay collector is on the roadmap" (`docs/trust-model.md:96-98`). [claimed]
- Ledger state. Same reason as ours: no compact proof exists (`trust-model.md`, "What cannot be proven").
- **A ledger whose successor closed empty.** Since Protocol 28 validators can agree on an empty ledger. The value then has an all-zero `txSetHash` and names the previous header directly (`core/src/herder/HerderSCPDriver.cpp:726-757`). Externalize always requires a transaction set that hashes to `txSetHash` (`certificate.rs:104-108`), and a search of its code and docs for the case finds nothing. So it would refuse. Safe, but a gap. We handle it (`next.empty` in `anchor`). [read, not run]

### ipsa verifier

`IPSA` = crate `stellar-consensus-verifier` 3.0.0 from [crates.io](https://crates.io/crates/stellar-consensus-verifier), published 2026-12-14. Tools: `scp-verify` 0.1.4, `scp-exporter` 0.1.0. Part of an IBC bridge between Stellar and Cosmos. **Its GitHub repository returned 404 on 2026-12-23 and 24**, so I read the published crates instead. [read]

- Same chain as ours, but each step returns a type that only the previous step can produce, so results cannot be read from an unproven header (`IPSA/src/verify.rs:283`, `:431`). [read]
- Signatures use `verify_strict`, which it says matches core since Protocol 25 (`src/primitives/scp/envelope.rs:160`, `SECURITY.md:95`). Ours also rejects small-order points and a non-canonical `s` (`ed25519_verify` in `src/curve25519.c`). [read]
- Input sizes are capped (1,000 envelopes, `envelope.rs:28`). Its changelog says it has fuzz targets, left out of the published package (`CHANGELOG.md:37`). [claimed]
- Reads all value types up to Protocol 30 but documents that it rejects a ledger whose successor closed empty (`SECURITY.md:46`). [read]
- **Its warning applies to us.** A 2-of-3 set shares one member between any two majorities, so one dishonest validator can get two values confirmed (`SECURITY.md:68`). Our testnet set is 2 of 3, and all three belong to one organization. [J]
- Reads one contract's published state root, not general ledger state. It does not submit.

---

## 3. Overlay clients

**stellar-overlay** (`reference/stellar-overlay`, c457bb5). Upstream `main` is the same commit. The only later activity is three dependency-update branches (`gh api .../branches`). Offers versions 38 and 35 (`stellar-overlay/src/handshake.rs:15-18`), so today's testnet refuses it. [read]

**yousifyou/js-stellar-node-connector** at 5f1c172. The stellarbeat library, archived upstream in 2024. The fork's changes in October 2026 are new default versions (3 lines in `src/node-config.ts`), a wider Node range, two examples and a readme (`gh api .../commits`). [read] It is the only overlay library I found whose defaults pass today.

**OBSRVR Radar** at 0ef5774. Also built on the stellarbeat code. Its connector defaults to 17/16, its deployment files to 41/40 (`packages/node-connector/src/node-config.ts:22-23`, `apps/backend/.env.dist:19-21`, `terraform/environments/production/variables.tf:95-108`). Checks the peer certificate and MAC (`packages/node-connector/src/connection/connection.ts:436`, `:740`) and SCP signatures (`packages/crawler/.../scp-envelope-handler.ts:54-68`). [read] Its live settings may differ. [not checked]

**StellarAtlas** ([Stellar-Atlas/StellarAtlas](https://github.com/Stellar-Atlas/StellarAtlas)) at a5433aa. Same connector. 930 commits from September 2026 to that one, the most active project here. Also runs archive verification workers (`README.md`, component table). [read]

**Pendulum spacewalk** at ea6f952. The only project that checks Stellar consensus inside another blockchain. It requires signatures from more than 2/3 of organizations, and more than half the validators in each (`pallets/stellar-relay/src/validation.rs:118-141`). [read]

**Not usable:** `anchor-tools/stellar-toml-lint`, at 5f4a1dd, has a handshake tester that cannot complete a real handshake. It signs the raw text `authcert` and uses an Ed25519 public key as the X25519 key (`src/overlay/handshakeTester.ts:193-207`). Core signs a SHA-256 of the network ID, a type number, the expiry and an X25519 key (`core/src/overlay/PeerAuth.cpp:29-32`). [read]

---

## 4. Archive and ledger tools

**rs-stellar-archivist** at 5eb15ea, v30.0.0. SDF's replacement for the Go archivist. The most complete archive checker I found: header, transaction set and result hashes, the chain across checkpoints, the new empty-ledger and millisecond rules (`src/xdr_verify.rs:5-21`), and each bucket file's SHA-256. Two gaps. It parses SCP files but verifies no signatures (`src/xdr_verify.rs:12`), and `bucket_list_hash` appears only in its tests, so buckets are not tied to a header. It shows that files match their names and each other, not that validators agreed to them. [read]

**Go SDK `historyarchive` and `ingest`** (stellar/go-stellar-sdk at 139e828, Apache-2.0, 2,917 lines for `historyarchive`). Checks bucket hashes against an expected value, and says that value should come from "captive-core running in unbounded mode" (`ingest/checkpoint_change_reader.go:213`). [read]

**Galexie** (stellar/stellar-galexie). Runs captive core and writes its output to storage (`internal/app.go`). Consumers trust whoever ran it. [read]

**remote-core-poc** (stellar-experimental, August 2026, no license). Streams ledgers from core to RPC over the network. Its checksum is xxhash64, which catches corruption, not lies (`README.md:55-60`, `internal/wire/wire.go`). [read]

**MailStone verifier** ([mailstone/mailstone-verifier](https://github.com/mailstone/mailstone-verifier) at 6ecc5ed, MIT). Verifies email certificates anchored on Stellar, including SCP signatures offline (`internal/anchorevidence/verify.go`). [read, not run]

**xdrcheck** ([tolgayayci/xdrcheck](https://github.com/tolgayayci/xdrcheck), Apache-2.0, protocol 30). Not a client. A set of rare but valid ledger records, made with real stellar-core. Useful as test input for our parsers. [claimed, not opened]

---

## 5. Official direction

| Change | Status | Effect on us |
|---|---|---|
| Overlay version rises with every protocol | **Landed.** CI fails a protocol bump without an overlay bump ([#5316](https://github.com/stellar/stellar-core/pull/5316), 2026-10-15). A daily job proposes raising the minimum once mainnet upgrades (`master/.github/workflows/overlay-min-version.yml`). Minimum is now 43 (`master/src/main/Config.cpp:165`) | One constant to change per protocol. Advertising a huge maximum also works today (`spec/01`, line 170) |
| Maximum message 16 MB to 5 MB | **Landed** in v29 (`core/src/overlay/Peer.h:26-27`) | Done (`MESSAGE_MAX` in `src/overlay.c`) |
| Tighter limits on requests from peers | **Landed**, July and August 2026 (a8c19227, 13758a22) | Per time window: 10 `GET_SCP_STATE`, and 5 requests for the same set (`master/src/overlay/Peer.cpp:61`, `:133`, `:1476-1495`). The rest are dropped |
| Empty ledgers (CAP-83) | **Live** since Protocol 28, but validators produce them only with parallel download on, which is still off by default (`master/src/main/Config.cpp:177`) | Handled. Matters more once it is turned on |
| Overlay v2 | **Prototype**, branch `overlay-v2-shared`, last commit 2026-12-07 (828c5331). The draft [#5147](https://github.com/stellar/stellar-core/pull/5147) is another, older branch, last updated 2026-05-01 | See below |
| Post-quantum validator signatures | **Discussion** [#2084](https://github.com/orgs/stellar/discussions/2084), opened 2026-12-16. Proposes Ed25519 plus ML-DSA, which "more likely" will serve "only as an emergency switch" | Would need ML-DSA verification. We can only sign |
| Pipelined consensus | **Community idea** [#2066](https://github.com/orgs/stellar/discussions/2066). A ledger would build on N minus k, not N minus 1 | Would change which set names our header |
| Compact proofs | No CAP found. A community project, Amaroo, proposes zero-knowledge proofs of ledger contents ([SCF page](https://communityfund.stellar.org/submissions/recYGi2v1s6t2mgLh)). The page says 150,000 dollars in round 46 [claimed] | Could replace large archive downloads |
| RPC that returns proofs | None among open stellar-rpc issue titles. Work there is on moving core to its own machine ([#1153](https://github.com/stellar/stellar-rpc/issues/1153)) | No official alternative to what we do |

### Overlay v2 in detail

From the branch's `README.md` and `docs/rust-overlay/`. [read]

- Transport is QUIC over UDP through libp2p, on the old port plus 1000. "No TCP fallback. QUIC only." (`transport.md:245`).
- Peer identity is a libp2p key "generated at startup", not the validator's key. Pinning a validator at connection time would no longer work. SCP signatures would still carry the trust.
- A transaction "goes only to the upcoming leaders, and validators keep no durable copy". The sender must resend until it lands.
- The prototype supports only tier-1 validators. Others would get a separate client-server service that sends EXTERNALIZE messages and the sets they name. That would be enough for our proof. [J] It "needs more design".

The author calls it a POC, "just meant to start a conversation". Treat it as direction, not schedule.

---

## 6. What this means for us [J]

**Worth keeping as ours**
- Submission and live verification in one program, within seconds, with no server that has to be trusted.
- No dependencies. The nearest verifier has 43 packages, the nearest submitter 121.
- Correct handling of empty successor ledgers.

**Clearly better elsewhere**
- **Trust model.** Externalize and ipsa support nested quorum sets and mainnet's organizations. Ours is a flat list of at most 8 with one threshold (`network` in `src/consensus.c`). Mainnet needs this.
- **Return values.** Externalize gets the plain values from an RPC and checks them, which costs no trust. We check events the same way (`each_event` in `src/store.c`), and show no return value.
- **Portable proofs.** An Externalize bundle can be checked offline by someone else, or in a browser. `pq result` checks an outcome later, but whoever uses it has to believe the header's hash that it is given.
- **Testing of the verifier on mainnet.** Both have tests with real mainnet votes (Externalize `tests/tamper.rs`, ipsa `tests/verify/forgery.rs`, `mutations.rs`). Ours forge votes, sets, headers, results and events (`pq/liars.c`, `tests/storetest.c`, `tests/prooftest.c`), but only for testnet's three validators.
- **Whole-archive checks.** rs-stellar-archivist. Not something to rebuild.

**Suggested order**
1. Check our proofs against Externalize on the same testnet ledgers. That would be an independent second opinion.
2. Nested quorum sets, before any mainnet work.
3. Consider writing Externalize's bundle format (`EXT/docs/bundle-format.md`) instead of inventing one. We could produce what it lacks: bundles before the archive is published.
4. Keep `overlay.c` small and separate. Do not build more on flood messages than submission needs.

---

## 7. Not verified

- **Nothing was run.** Every entry about being accepted comes from comparing version numbers with core's rule, except our own.
- **Live settings** of OBSRVR Radar and StellarAtlas. Only repository defaults were read.
- **ipsa's repository.** Gone from public GitHub, reason unknown. The crates may not match later private work. Its changelog mentions an audit. I did not find the report.
- **Amaroo.** I found no public code.
- **Behavior on empty ledgers** in Externalize. Read from code, not tried. I did not look for a real example on either network.
- **Core 30.1.0**, which testnet runs. Its source is not public (`spec/01-overlay-wire.md:26`).
- **Opened only by name or description:** grandima/stellar-handshake (Rust, 2023), stagerightlabs/bloom (PHP), budlum-xyz/budlum, thruputchain/scp, khoap1220-hue/stellar-xdr-checkpoint-toolkit, john-stellar/galexie-observer, p2pobservatory/stellar-crawler.
- **Coverage.** GitHub code search caps results and skips large files and most forks. I found no Zig, Python or C overlay client. That is a good search, not proof there is none.
