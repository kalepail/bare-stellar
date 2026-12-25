# Legacy

One client for everything, two languages, and the contracts written in them. Nothing uses it, nothing tests it, and it cannot be built any more: it needs an older `src/` that this repository does not have. It is kept to be read. Contracts that are on testnet stay there.

| | |
|---|---|
| `lang/wire/hash.wire` | the wallet that needs only SHA-256 (SLH-DSA, 1,025 bytes, 36,769 stroops a payment). The one to bring back if ML-DSA is broken, if money has to stay for many years, or if Stellar gets a host function for such signatures. `src/slhdsa.c` signs for it |
| `lang/`, `src/lang.c`, `src/wire.c` | the languages Cable and Wire, their compilers, and contracts written in them: a vault, a pool, a token, a batch, and a compiler that is a contract. Older wallets, which need Ed25519, are in `lang/wire/legacy` |
| `src/main.c` and the rest of `src/` | `bare`, one client for everything, and what it alone needed |
| `tests/` | what tested all that |
| `tweet-token/` | the four tokens before the one that was posted, the tools that made them small, and the harness around brson's fuzzer |

Why it was retired: [spec/17](../spec/17-pq.md). What was learned on the way: [spec/12](../spec/12-smallest-contracts.md), [13](../spec/13-contracts-calling-contracts.md), [14](../spec/14-quantum.md), [15](../spec/15-tweet-token.md), [16](../spec/16-testnet.md).
