# Every contract we have, and what is peculiar about it

All of them are compiled by `./build.sh`, by both compilers with the same result, and tested. Sizes are bytes of wasm.

## Wallets

Take `pq`. For money that stays for years take `hash`, which does not depend on ML-DSA.

| | Size | Sends | Deposits, swaps | Peculiar |
|---|---|---|---|---|
| [`pq`](pq.wire) | **207** | any asset | yes | The default. **Safe from quantum computers** as long as ML-DSA-65 is: that is the only signature it wants. Its first instance creates all the others, so it needs no `maker`. Stores nothing. One payment costs 22,185 stroops |
| [`hash`](hash.wire) | 1,025 | any asset | yes | **Safe from quantum computers.** Checks an SLH-DSA signature itself, with nothing but SHA-256. Stores nothing. One payment costs 36,769 stroops and takes a second to sign |
| [`setup`](setup.wire) | 112 | | | Stores one address and turns into the contract you name. Creates `vault`, and the legacy `small` |
| [`maker`](maker.wire) | 99 | | | Creates `hash` wallets, for anybody, and can create nothing else. So their addresses stand for their code too, and money can arrive before they exist. It is on testnet |

Which one is safe against what, and why they are this small: [spec/12](../../spec/12-smallest-contracts.md). Quantum computers: [spec/14](../../spec/14-quantum.md).

Any other contract is as safe from quantum computers as its owner. An ordinary account as the owner is not, but `pq` and `hash` can own a `pool`, for example.

## Legacy

In [`legacy/`](legacy), kept for the history and for wallets that exist. **Do not create new ones.** All but `lattice` and `lattice-only` obey an ordinary account, so whoever breaks its Ed25519 key has the money. They are still built, and all but the two lattice ones are still attacked in the test host. Those two only have to compile to the bytes that were tested. `bare` does not know any of them: to use one that exists, take version `8cac4b0`. `pq` does what they do. `once` is not safe even with a safe owner: the money is there before the contract is, and until then only the key of an ordinary account protects it.

| | Size | Sends | Deposits, swaps | Peculiar |
|---|---|---|---|---|
| [`wallet`](legacy/wallet.wire) | 134 | any asset | no | Stores nothing: its address already says whose it is. Cheapest to use |
| [`small`](legacy/small.wire) | **109** | any asset | yes | Least code. Has no function for paying: it only answers when an asset asks whether it agrees. Stores its owner. About 3,100 stroops more per payment. Can only be created through `setup` |
| [`account`](legacy/account.wire) | 131 | any asset | yes, by design | `small` with its own constructor, so it needs no `setup`. Tried in the test host only |
| [`owned`](legacy/owned.wire) | 131 | one asset, chosen when it is created | no | If the owner signs a payment for somebody else to send, that person can change the function's name. Harmless for XLM, not for every asset |
| [`purse`](legacy/purse.wire) | 122 | any asset, through an allowance | no | Anybody can call it. All they can do is cancel the allowance or send the money to its owner. Never approve the purse itself as a spender |
| [`once`](legacy/once.wire) | **78** | one payment | no | The smallest. Has no code at all: creating it is the payment. What is left in it is lost |
| [`lattice`](legacy/lattice.wire) | 230 | any asset | yes | **Safe from quantum computers** as far as anybody knows. No longer recommended, because it still needs Ed25519. Wants two signatures, ML-DSA-65 and Ed25519, so one of them may turn out to be weak. Stores nothing. One payment costs 22,611 stroops |
| [`lattice-only`](legacy/lattice-only.wire) | **193** | any asset | yes | ML-DSA-65 alone, so Ed25519 is not why: it needs `maker`, which `pq` does not. Together they are 292 bytes to its 207. `bare` does not sign for it |

## Contracts that work with others

| | Size | Peculiar |
|---|---|---|
| [`coin`](examples/coin.wire) | 209 | A token. Does not check that the receiver is an address |
| [`vault`](examples/vault.wire) | 279 | Deposits. Created through `setup`. What is sent to it without `deposit` stays there |
| [`pool`](examples/pool.wire) | 336 | Swaps. **While one side is empty, the other is free for anybody**, so fund and empty both sides in one `batch`. Its owner cannot be a `wallet` |
| [`batch`](examples/batch.wire) | 138 | Several calls, all or none. Everyone agrees to their own calls, not to the list. Money sent to it belongs to anybody |

What was tried, and the transactions on testnet: [spec/13](../../spec/13-contracts-calling-contracts.md).

## Variants

The same contracts with something traded for something else.

| | Size | Instead of | What you get, and what it costs |
|---|---|---|---|
| [`coin-strict`](variants/coin-strict.wire) | 220 | `coin` 209 | Refuses to send to anything that is not an address |
| [`coin-checked`](variants/coin-checked.wire) | 223 | `coin` 209 | Checks the receiver and what its creator says there is, all with one multiplication. Has to be looked at again if Stellar adds new types |
| [`coin-installed`](variants/coin-installed.wire) | **193** | `coin` 209 | No constructor. Needs [`setup-any`](variants/setup-any.wire), 120, to create it |
| [`pool-installed`](variants/pool-installed.wire) | **289** | `pool` 336 | No constructor. Needs [`setup-pool`](variants/setup-pool.wire), 132, to create it |
| [`batch-signed`](variants/batch-signed.wire) | 163 | `batch` 138 | One person signs the whole list. Whoever sends it for them can leave nothing out |
| [`hash-small`](variants/hash-small.wire) | **983** | `hash` 1,025 | The smallest that needs nothing but SHA-256. About 600 stroops more per payment. `bare` does not sign for it |
| [`bank`](variants/bank.wire) | 396 | `coin` and `vault` 488 | Both in one. Deposits can be passed on like a token. Every call costs more |

## Issued assets

XLM is not special to any of these: the asset is an argument. On testnet with an asset we issued, [`CANGTP…`](https://stellar.expert/explorer/testnet/contract/CANGTPX2NJ4A73EGJK74RDO5WEWCWT3PBY36XYGB3VCEYL32FWITFZNL):

| | Ledger | Fee in stroops |
|---|---|---|
| An ordinary account pays the `wallet` | [6407733](https://stellar.expert/explorer/testnet/tx/75c84f3909a4368b3dafd6611a9c034ceb1dabc22e46bcccdd935ff16f478906) | 102,002, mostly rent for its first balance |
| The `wallet` pays an ordinary account | [6407734](https://stellar.expert/explorer/testnet/tx/57f8f89d4973976a3a850c8787017cf8e3d74b7330cda583d54e5a122a32b2c6) | 7,180 |
| The `wallet` pays another contract | [6407735](https://stellar.expert/explorer/testnet/tx/c74c91fc6075b46908909366ea870b8293d1b315f8504a25025da2c508c7bed0) | 101,976, mostly rent, the same |
| `small` pays another contract | [6407743](https://stellar.expert/explorer/testnet/tx/5cfd61afa252ab59ce190b93f038a8d5689d3af45fa04487c29d042146b4fcce) | 10,628 |
| Strangers try both | [wallet](https://stellar.expert/explorer/testnet/tx/1664bf5870fb52e5b1419199df58c4bc4b57a168877251dc212238befddfdf6c), [small](https://stellar.expert/explorer/testnet/tx/17315d6861c2438bb3a680cdd08eed002d940cf0d2eee3dcc8bb08b8e26c1e76) | refused |

- **Contracts need no trustline.** They can receive any asset at once. An ordinary account still needs one, or the payment fails.
- **Nothing arrives by an ordinary payment.** Those only go to accounts. Whoever pays a contract has to call the asset's `transfer`, as `bare pay` does. Not every wallet or exchange can.
- **The issuer keeps the powers they have over anybody.** If the asset allows it, they can freeze what a wallet holds or take it back. Nobody can do that with XLM.
- **An asset has to be put on the ledger as a contract once**, by anybody. The common ones are.
- **Balances keep themselves alive** for 30 days after each use. The wallet's own code does not, so `bare renew` is still needed. For a balance nobody touches: `bare renew KEYFILE DAYS ASSET-CONTRACT - '+data:[sym:Balance,WALLET]'`.
- **`bare pay` only sends XLM.** For another asset use `bare invoke`. That reaches contracts, but not yet ordinary accounts, because `bare` cannot name a trustline. When a contract gets an asset for the first time, the call also has to name the issuer: `+balance:G-ISSUER`. The payments to and from an ordinary account above were sent with Stellar's own command line tool.
