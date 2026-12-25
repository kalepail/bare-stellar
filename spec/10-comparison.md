# 10. How this compares

Measured 2026-12-23, except where another date stands. Clients are surveyed in `07`, languages in `08`, security in `09`. This file holds the numbers.

**Labels.** [run] measured here. [calc] worked out from the network's rules and settings. [read] from code or documents.

## Contracts: one token, four ways

The same token (admin, mint, transfer, balance, total, events) and the same counter, written in Cable (`legacy/lang`), Soro (commit 1d7b383) and Rust (soroban-sdk 30.1.0). "Template" Rust uses the standard build settings, `opt-level = "z"`. "Tuned" is built for speed: `opt-level = 3` and a small stack (`-C link-arg=-zstack-size=4096`), which keeps the memory that the host has to set up small. Sources are in `legacy/tests/compare`. CPU figures come from the real protocol 30 host, run by `tests/hostcheck`. [run]

| | Cable | Soro | Rust, tuned | Rust, template |
|---|---|---|---|---|
| Token, bytes | **753** | 1,572 | 2,437 | 2,177 |
| ...code alone, without what describes it | **721** | 1,118 | 1,785 | 1,525 |
| Counter, bytes | **187** | 233 | 479 | 480 |
| ...code alone | 155 | **148** | 196 | 197 |
| Transfer, CPU instructions | **283,633** | 312,854 | 305,221 | 433,826 |
| Mint | **245,824** | 276,259 | 275,458 | 401,399 |
| Read a balance | **204,310** | 232,267 | 233,943 | 358,872 |
| Increment | **141,874** | 142,373 | 156,193 | 279,073 |
| Launch on testnet, paid in XLM, at that day's rent | **0.3165** | 0.4181 | 0.5203 | 0.5003 |
| 120 days of code rent on mainnet, XLM [calc] | **2.58** | 3.42 | 4.26 | 4.10 |

The rent rate on testnet was then 1,957. At the lowest it can be, 1,000, as on 2026-12-25 and as on mainnet, a launch costs about half.

Fees actually paid for a repeat transfer were 8,645 stroops for all four when they declared the same resources. The fee follows what is *declared*, not what is used. With the figures our compiler derives, the Cable token paid 6,086. [run]

Built again on 2026-12-24, Cable and Soro gave the same bytes and the same instructions. Rust, built with version 30.0.1 of Stellar's command line, was 43 bytes larger and took about 4,800 instructions more. The exact settings of "tuned" were not kept. The ones above come within 25 bytes and 25 instructions of that column, beyond this difference. [run]

**Read these with care:**

- Soro and Rust ship an interface description, so other tools can list their functions. Ours does not.
- Our amounts stop at 2^55 - 1. Theirs are full 128-bit.
- One small token and one counter. No allowances, metadata or rent extension.
- Most of a call's cost is the host's work, which no language can reduce. That is why the CPU gap to Soro and tuned Rust is about 10%, and the size gap is larger.

## Clients: one payment

Five payments each, on testnet, with the legacy client `bare`. [run]

| | `bare` | Official CLI through an RPC server |
|---|---|---|
| Time until included | 4.6 to 4.9 s | 3.5 to 5.9 s |
| Time until inclusion is proven | 10.0 to 10.3 s | never: the server's word |
| Time until the outcome is known | up to about 5.5 minutes, proven | same as inclusion, the server's word |
| Memory | 1.9 MB | 27 MB |
| Program | 154 KB | 135 MB |
| Servers to run or trust | none, 2 of 3 validators | one RPC server |

The five payments of each kind were not sent at the same moment. Most of the time is waiting for the next ledger, so a second either way is luck.

`bare` proves the outcome from the archives. `pq`, the client in use, reads it from [a public store](18-what-a-ledger-did.md) and has it, proven, about 12 seconds after sending. The program has 84 KB.
