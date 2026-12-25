# 08. Other ways to write Stellar contracts

Surveyed 2026-12-23, checked against the sources again on 2026-12-24. Every statement about another project holds for the commit or version named with it. Nothing below was built or run for this survey; sources were cloned and read.

Marks: **[code]** I read it in source. **[claim]** a README, doc or report says so. **[inferred]** my reasoning. Repos are cited as `owner/repo@commit path:line`. "Ours" is Cable, in `legacy/lang/` and `legacy/src/lang.c`, which is not developed any more. "Soro" is `reference/sorolang` at 1d7b383.

## Short version

- **Is working out the footprint at compile time new?** Not as an idea. CoSplit (PLDI 2021, for Zilliqa) published the same rule: a map access is known in advance when its key is a parameter of the call. On Stellar, I found no other language or compiler that outputs enough to build a transaction without simulation. That is a statement about my search, not proof.
- **The nearest things on Stellar** are Soro's `audit` (lists storage sites per function for a reviewer, builds no keys), the JavaScript and Go SDKs (one hard-coded token transfer), and PageBook (keys worked out by hand).
- **What breaks it first** is not the language. A transaction must say which entries are archived, and only ledger state tells you that. We mark none, and our contracts do not extend their own rent, so an entry hits this about 7 days after it is created on testnet (120 days on mainnet) unless someone renews it.
- **What breaks it next** is calling other contracts, then keys or signers that come out of storage.
- **Soro is the serious comparison.** It does far more than ours: 8 integer types, cross-contract calls, rent, an interface description, tests, a prover. It was also ten days old, unaudited, and about 14,000 lines of core compiler with 232 locked packages against our 641 lines and none.
- **Almost nobody ships anything but Rust.** Of 6,550 mainnet wasm files, 6,502 carry the Rust SDK's markers and 7 carry AssemblyScript's.

## Comparison

Spec = the module carries `contractspecv0`, so other tools can list its functions. Deps = packages in the lockfile unless noted.

| Language | What it is, last commit | Protocol | Needs | Deps | Spec | Overflow | Argument types checked | Auth | Published size or cost |
|---|---|---|---|---|---|---|---|---|---|
| **Ours** | own language to wasm, one pass | 30 | C compiler | 0 | no | stops | yes, all | `auth` on own parameter only | counter 187 B, token 753 B |
| **Rust soroban-sdk** 30.1.0 | official, 2026-12-18 | 30 | Rust, wasm target | 304 (117 reachable from the SDK) | yes | stops if the Cargo profile says so | yes | by hand | token 2,029 B [1] |
| **Soro** | own language to wasm, 2026-12-23, repository created 2026-12-13 | 28, 30 | Rust to build it | 232 | yes | stops | yes; nested values partly | by hand; `audit` flags gaps | token 1,571 B [1] |
| **Blood** 0.0.19 | general language, "early pre-alpha", 2026-12-23 | 30 as tested [1] | blood, Binaryen, wasm-ld | not counted | from hand-written JSON [1] | in library code [1] | in library code [1] | `Authorized` type in library [1] | token 3,750 B [1] |
| **Solang** 0.4.0 | Solidity to wasm, "pre-alpha", 2026-12-21 | 23 | LLVM 16, Rust | 632 | yes | stops, two exceptions [2] | **not `u32`, `i32`, address** | `requireAuth` | larger than Rust in 23 of 23 pairs; in 18 with `--release` [2] |
| **PySoroban** 0.20.0a2 | typed Python subset to wasm, 2026-10-24 | 25 | Python 3.9 | 1 direct | yes | **32/64-bit wrap**; 128/256 stop | 64-bit yes; rest not confirmed | `require_auth` | `Map` 726 B [claim] |
| **AssemblyScript SDK** 1.2.0 | archived, 2026-12-03 | 23 | Node | 1 direct, 2 dev | from `contract.json` | 128-bit helpers checked | on conversion | by hand | none found |
| **Zig SDK** | "toy experiments", 2026-03-20 | 25 | Zig 0.15 | 0 | yes, at compile time | depends on build mode | **no** | by hand | token 7,369 to 7,482 B [3] |
| **C SDK** | "toy experiments", 2026-03-02 | 25 | clang, lld | 0 | written by hand in `.S` | 128-bit helpers checked | only if you call `require_*` | by hand | none found |
| **Kyne** | own language to Rust, 2026-08-05, unfinished | SDK 23.5.3 | Rust | 35, plus the SDK | via Rust | stops | via Rust | security analyzer is a stub | none found |
| **Tama** | Python to Rust, 2026-05-20 | SDK 20.5.0 | Rust | 6 direct, plus the SDK | via Rust | stops | via Rust | via Rust | none found |
| **Helium Airship** | Lean 4 to wasm, several chains, 2026-12-05 | 21 | Lean 4.14 | not counted | yes | not checked | not checked | not checked | 1,960 and 3,493 B [claim] |
| **Hand-written WAT** | examples only | 20 to 25 | wasm tools | 0 | optional | by hand | by hand | by hand | 65 B, does nothing |

[1] Measured in a separate comparison that is not published. The tokens in this column are different programs with different features, so do not rank by size.
[2] `aryanbaranwal001/antlion@763c92e report.md`, against Solang v0.3.5-88, older than the commit I read.
[3] `ABS-gmbh/Zig-Soroban-SDK-Experiments@d986834 results/REPORT.md`; the Rust version there is 6,789 B.

## Footprints without simulation

### What Stellar requires

- Every transaction declares its ledger keys before it runs, and touching anything else fails. "This limits transactions to those which have static footprints"; contracts with dynamic ones "need to be run twice" (`stellar-protocol core/cap-0046-05.md:116-118, 182-189`).
- **The protocol designers chose simulation on purpose.** CAP-66 worried that developers would "avoid preflight by creating transaction footprint and resource declarations manually", and says full state archival with proofs would make that "largely impossible" (`core/cap-0066.md:663-684`). That stage is not live, but it is the long-term risk to our idea.

### Who has done part of this on Stellar

| Who | What it derives | What is missing |
|---|---|---|
| Soro `audit` | Per function: storage names read, written, deleted, extended; sites such as `write totals[user]`; auth; external calls | No ledger keys, no transaction. Its header says it "never certifies authority" (`src/audit.rs:1-2`) |
| JavaScript SDK `addSacTransferOperation` | Full footprint and auth for one token transfer; "removes the need for simulation" (`src/base/transaction_builder.ts:797-807`) | One function, written by hand |
| Go SDK `NewPaymentToContract` | Same (`txnbuild/invoke_host_function.go:54-161`) | Same |
| PageBook | Client computes keys and adds spares: "predictable keys ⇒ paddable footprints" (`tomerweller/pagebook docs/03-soroban-constraints.md:81`) | By hand, for one contract |
| soroban-upgrade-safeguard | Reads wasm: which function does which storage operation, and its durability | Key is always unknown (`ShippedLabs/...@0112aaf src/storage_inference.rs:172`) |
| storage-schema | Proposes a `contractstoragev0` section describing key shapes (`sorobase/storage-schema@8b9fe0c SPEC.md`) | Does not say which function touches which key |

Searches of Stellar's protocol discussions and SDK, CLI and host issues found no proposal for compiler-derived footprints. I read titles only.

### How others did it

| System | Method | Where it gives up |
|---|---|---|
| **CoSplit / Scilla** ([paper](https://ilyasergey.net/assets/pdf/papers/cosplit-pldi21.pdf)) | Analyses ordinary contracts. "We only assign an informative effect to accesses when the keys used to index into the map are transition parameters" | Falls back to an "uninformative effect". One contract per transaction. Built for sharding, not to skip simulation |
| **Solana, Anchor** ([docs](https://solana.com/docs/programs/anchor/pda)) | Caller lists accounts. The interface file publishes how addresses are derived from constants, arguments and other accounts | Variable-length lists; addresses seeded by account data need a network read ([docs](https://solana.com/developers/docs/tokens/extensions/transfer-hook-integration)) |
| **Solang, Solana target only** | Collects accounts through the call graph, including called contracts (`src/codegen/targets/solana/accounts/account_collection.rs`) | Error if one function calls the same contract twice; only in external functions. Not used for Soroban |
| **Aptos AIP-56** ([text](https://github.com/aptos-foundation/AIPs/blob/main/aips/aip-056-resource-access-control.md)) | Programmer writes `writes *(to)` | Order books and tables keyed by address "cannot be expressed naturally" |
| **Sui** ([docs](https://docs.sui.io)) | Transaction lists its input objects | Child objects are found while running |
| **Ethereum** | EIP-2930 lists are optional; `eth_createAccessList` is a simulation | EIP-7928 records the list while building the block instead |
| **Starknet** ([post](https://www.starknet.io/blog/starknet-performance-roadmap)) | None. "We do not know the transaction dependencies in advance"; run, detect clashes, re-run | |

**What is different about ours** [inferred]. CoSplit accepts any program and reports that it does not know when it fails. We reject the program, so every contract that compiles has a complete plan. And we use the plan to build the transaction itself.

### Where it stops working

| Cause | Why | What can be done | Basis |
|---|---|---|---|
| **Archived entries** | The transaction must list which keys are archived (`cap-0066.md:380`). That is ledger state, not program text. Calls always send an empty list (`w_soroban_data` in `src/tx.c`), so they fail with `ENTRY_ARCHIVED` (`spec/04` section 3.5) | Restore the entries first, as `bare renew` and `pq renew` do, or extend their rent so that they stay live | source |
| **Calling another contract** | You need its plan too, and its address. If the address is stored, you need a read. If it is upgraded, your plan is stale | Allow only callees whose plan is known; pin them by code hash. The built-in token contract is fixed, which is why the SDKs can hard-code it | CoSplit and Solang limits; rest inferred |
| **Key or signer read from storage** | An admin, an owner, the next free id | Pass it as a parameter and compare. CoSplit suggests exactly this, and our `mint(by, ...)` does it. A stale value fails safely | source |
| **Keys the call invents** | Counters and order books: another call may take the id first | Declare spare keys, or retry. Soro's PageBook port returns key hints from a simulated quote (`examples/pagebook/pagebook.soro:514`) | source |
| **Lists of keys** | The number of entries varies per call | Still knowable if the list is an argument; needs a richer plan than ours | inferred |
| **Accounts that are contracts** | `auth` on one runs its `__check_auth`, which is arbitrary code with its own entries (`core/cap-0046-11.md:374, 450`) | Needs that account's plan. We refuse any signer but the sender (`contract_call` in `legacy/src/contract.c`) | source |
| **Resource amounts** | The footprint is exact, but instruction counts are not. We declare 1,000,000 plus 1,000 for each byte of the contract, and 20,000,000 more if the function has a loop, which is a guess (`most_work` in `legacy/src/lang.c`) | Go's fixed numbers became too low in protocol 26 and calls failed ([PR 5921](https://github.com/stellar/go-stellar-sdk/pull/5921)). Ours can fail the same way | source |
| **Branches** | The plan lists both sides of every `if` | Accept it: unused entries cost fees that are not refunded (`spec/04`), and unused writes block parallel execution | source, inferred |

**The 7 days**: a new persistent entry lives at least 120,960 ledgers, about 7 days at 5 seconds each, and our contracts never renew one. That is testnet's setting; mainnet's is 2,073,600, about 120 days (`spec/04` section 2.4). This includes the contract's own code and instance. It is the first thing a real user would hit.

**Rejected today but knowable** [inferred]: keys built from parameters alone, such as `allowance[from, spender]` or `balance[n / 2048]`. The client can compute these. Anchor's published seeds are the model. This would add allowances without losing the guarantee.

**Not published**: our plan lives only in the compiler's output. Another tool holding just the wasm cannot use it. A custom section would fix that, and storage-schema shows what one could look like.

## Notes per language

### Soro (`reference/sorolang`, 1d7b383)

Local clone. On 2026-12-24 upstream was at e929a3b, 24 commits further, and still changing daily. **MIT license since 2026-12-23**, which 1d7b383 does not have yet. No release, one author.

**Checked by the compiler [code]**
- *Effects*: reads, writes, deletes, rent changes, events and auth are collected per function and through calls (`src/ir.rs:278-325`; reads in `src/ir/expressions.rs:299, 465`). Recursion is refused (`src/ir.rs:540`). A `view` function that does anything but read or fail is refused (`src/ir.rs:591`).
- *Storage types*: every entry has a declared class, key types and value type. No implicit widening.
- *Authorization*: **not enforced.** A public function that writes without auth compiles. `audit` prints a `review` line such as `public-mutation`; the test is named `public_writes_are_reviewable_not_forbidden`.
- *Audit lock*: `audit --lock` saves storage layout, sites and policies. Later `audit` runs fail if they changed.
- *Certora*: `spec {}` blocks hold invariants and rules, with ready-made profiles for tokens, ownership, pausing and upgrades. Limits it states: `i128` only within ±2^48; events, scoped auth, cross-contract calls and upgrades are not modelled (`README.md`, Limitations). Needs Java 21, z3 and cvc5.

**Footprints: no.** Nothing in the source builds a footprint or resource record. Its docs deploy and call through the `stellar` CLI, which simulates (`docs/src/content/docs/start.md:44-52`). `PLAN.md:19` says "per-function footprints", but these are storage names, not keys. The audit walk goes further, with keys written in terms of parameters, `stored(owner)` for values from storage, and `?` for unknown. It stops at 32,768 steps (`src/audit.rs:452`) and at other contracts: "behavior unverified" (`src/audit.rs:228`). It has most of what a footprint needs. **If Soro wanted our feature, it is close.**

**The rest**
- *Types*: signed and unsigned 32, 64, 128 and 256-bit integers, all checked; bool, Symbol to 32 characters, String, Bytes, BytesN, Address, MuxedAddress, vectors, maps, tuples, options, records, enums, unions.
- *Calls to other contracts*: typed interfaces, `call`, `try call` (void and some scalar results), and passing on authorization. It does not check the deployed contract matches.
- *Rent*: `extend entry to X threshold Y` and `extend instance`. Audit flags entries nobody renews.
- *Interface description*: written at `src/backend.rs:1416` with functions, events, errors and docs.
- *Tests*: written in the language and run on the real host; property tests, fuzzing, hostile contracts, mutation, and comparison against a reference wasm.
- *Dependencies*: 232 packages in `Cargo.lock` (`grep -c '^\[\[package\]\]'`), 8 direct and 3 for tests. My walk of the lockfile reaches 210 from the non-test ones, an upper bound.
- *Size*: 35,650 lines in `src` (`wc -l`). Core compiler, my selection, leaving out Certora, audit, guarantees and the test runner: 14,167, or 13,356 without blank and `//` lines. Some inline tests are still in that count.
- *Limits it states*: not audited; imports are local files only; nested argument checks are partial. PR 304, "Fix Soro-specific security audit findings", was merged on 2026-12-23, after this commit.
- *Its own figures [claim]*: against Rust, median 27.8% smaller wasm and 26.1% fewer instructions (`README.md`, `conformance/README.md`). The independent comparison found it smaller too, but slower on a compute-heavy loop: 3,638,664 against 1,374,952 for tuned Rust [1]. It has no loop statement.

### Rust soroban-sdk (`stellar/rs-soroban-sdk@47c3174`)
The official SDK and the baseline. The 117 reachable packages are an upper bound that includes the native test host. No footprint feature.
- *Variants*: soroban-kit (since December 2023) adds macros on top. The "tweaked" SDK (2023) is an old fork. soroban-flux adds compile-time number constraints and calls itself a feasibility spike.
- *Minimal SDKs*: I found none. **Slender is a lending protocol** (`eq-lab/slender`), not an SDK. Contracts depending on `soroban-env-guest` directly exist (Certora's prover tests), but the one I opened uses the full SDK as well.

### Blood (`anomalyco/blood@5b03d46`)
Searching its source for "soroban" or "stellar" finds nothing: Stellar support is about 800 lines written for the comparison [1]. Its `needs { Read, Write }` lists tell you *whether* a function writes, not *which* entry.

### Solang (`hyperledger-solang/solang@a683077`)
- Writes protocol 23 (`src/emit/soroban/mod.rs:26`) and `contractspecv0` (`:478`).
- **Does not check `u32`, `i32` or address arguments**: they are unpacked or passed on without looking at the type (`src/codegen/targets/soroban/encoding.rs:259` and the `Uint(32)` case). antlion measured this as its top finding: an `i32` of -1 sent for a `u32` becomes 4294967295. The host still rejects a non-address at `requireAuth`.
- antlion's second finding: storage past the 15th slot fails. I did not check whether that is fixed.
- antlion also found that calling another contract through a Solidity interface makes the compiler crash; only the low-level form compiles.
- The Stellar docs advise against production use ([page](https://developers.stellar.org/docs/learn/migrate/evm/background/solidity-support-via-solang)).

### PySoroban (`ligulfzhou/pysoroban@75e04a9`)
The closest in spirit to ours: a small language straight to wasm with no LLVM, 6,810 lines of Python. It has all three storage classes, rent, cross-contract calls and custom accounts. 32 and 64-bit arithmetic wraps silently (`docs/LANGUAGE.md:91-94`), which ours never does. Says "not production funds".

### Small SDKs
- *Zig* (`stellar-experimental/zig-soroban-sdk@00af602`): the spec is generated by the compiler itself, about 5,100 lines. `fromVal` copies the value with no type check (`lib/val.zig:219`). Benchmarks [3]: small builds wrap silently, safe builds stop; calls cost about 4% more CPU than Rust.
- *C* (`stellar-experimental/c-soroban-sdk@18aac73`): one 913-line header. Type checks are macros you must remember (`sdk/soroban.h:190`).
- *AssemblyScript* (`Soneso/as-soroban-sdk@24594b7`): "no longer maintained", and points to Rust.
- *WAT*: `FredericRezeau/tiny-soroban` is a 65-byte contract with mainnet transactions listed.

### New languages that go through Rust or Lean
- *Kyne* (`kyne-lang/kyne@cee9df4`), 14,417 lines: only Counter and Token work end to end.
- *Tama* (`codegeni3/tama@5f7b40c`), 679 lines.
- *Helium Airship* (`0xStruct/helium-airship@130fa30`), 7,454 lines of Lean: has proofs of its math; targets four chains. Writes the interface description itself (`Soroban.lean:288`).
- *Quasar* writes calls, not contracts.

### Not found
No Go, Move, Vyper, Cairo or plain JavaScript/TypeScript compiler for Soroban. AssemblyScript is the only TypeScript-like one.

### What is on mainnet
From `stellar-experimental/contract-wasms@97d3698`, which grows every day: 6,550 files, 6,502 with Rust SDK markers, 7 AssemblyScript (all look like examples), 41 with no markers. 23 of those 41 have Rust-looking names. Kyne and Tama output would count as Rust.

## What I could not verify

- **None of these was built or run for this survey.** Sizes and costs are other people's. `spec/10` has measurements of Soro and Rust.
- **"First on Stellar"** rests on GitHub and web search. Several GitHub code searches returned nothing at all, which may mean a weak index. Private work would not show up.
- Whether Solang's slot limit and interface-call crash are fixed in the commit I read.
- Argument checks in PySoroban beyond 64-bit integers, and all safety checks in Helium.
- Dependency counts for Blood and Helium. The AssemblyScript SDK has no lockfile, so only direct ones are given.
- Whether Soro's test, fuzzing and prover features work as described: only the code and docs were read.
- What changed in Soro after 1d7b383, except the license and PR 304.
- PySoroban's `Map` of 726 B: not found again in its README or docs on 2026-12-24.
- When, or whether, full state archival with proofs will ship.
