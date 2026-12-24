# 10. How this compares

Measured 2026-12-23. Clients are surveyed in `07`, languages in `08`, security in `09`. This file holds the numbers.

**Labels.** [run] measured here. [calc] worked out from the network's rules and settings. [read] from code or documents.

## Contracts: one token, four ways

The same token (admin, mint, transfer, balance, total, events) and the same counter, written in bare, Soro (commit 1d7b383) and Rust (soroban-sdk). "Tuned" Rust uses the smallest build settings found, "template" the standard ones. Sources are in `legacy/tests/compare`. CPU figures come from the real protocol 30 host, run by `tests/hostcheck`. [run]

| | bare | Soro | Rust, tuned | Rust, template |
|---|---|---|---|---|
| Token, bytes | **753** | 1,572 | 2,437 | 2,177 |
| ...without the interface description | **721** | 1,118 | 1,785 | 1,525 |
| Counter, bytes | **187** | 233 | 479 | 480 |
| ...without the interface description | 155 | **148** | 196 | 197 |
| Transfer, CPU instructions | **283,633** | 312,854 | 305,221 | 433,826 |
| Mint | **245,824** | 276,259 | 275,458 | 401,399 |
| Read a balance | **204,310** | 232,267 | 233,943 | 358,872 |
| Increment | **141,874** | 142,373 | 156,193 | 279,073 |
| Launch on testnet, paid in XLM | **0.3165** | 0.4181 | 0.5203 | 0.5003 |
| 120 days of code rent on mainnet, XLM [calc] | **2.58** | 3.42 | 4.26 | 4.10 |

Fees actually paid for a repeat transfer were 8,645 stroops for all four when they declared the same resources. The fee follows what is *declared*, not what is used. With the figures our compiler derives, the bare token pays 6,086. [run]

**Read these with care:**

- Soro and Rust ship an interface description, so other tools can list their functions. Ours does not.
- Our amounts stop at 2^55 - 1. Theirs are full 128-bit.
- One small token and one counter. No allowances, metadata or rent extension.
- Most of a call's cost is the host's work, which no language can reduce. That is why the CPU gap is about 10% and the size gap is larger.

## Clients: one payment

Five payments each, on testnet. [run]

| | bare | Official CLI through an RPC server |
|---|---|---|
| Time until included | 4.6 to 4.9 s | 3.5 to 5.9 s |
| Time until inclusion is proven | 10.0 to 10.3 s | never: the server's word |
| Time until the outcome is known | up to about 5.5 minutes, proven | same as inclusion, the server's word |
| Memory | 1.9 MB | 27 MB |
| Program | 154 KB | 135 MB |
| Servers to run or trust | none, 2 of 3 validators | one RPC server |

The five payments of each kind were not sent at the same moment. Most of the time is waiting for the next ledger, so a second either way is luck.
