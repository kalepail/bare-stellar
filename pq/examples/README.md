# Other wallets like it, to look at

Three smaller ways to do what [`pq.wat`](../pq.wat) does. Each gives up something. They have no client, only [a page on the website](https://wallet.stellar.buzz/wallets) that shows them and has them to download. `python3 pq/attacks.py` attacks them as hard as `pq` itself: replays, forged and damaged signatures, strangers who call everything, and every byte changed.

| | Bytes | On the ledger, for each wallet | Rent for a year, XLM | A payment, stroops | The key |
|---|---|---|---|---|---|
| [`pq`](../pq.wat), the one to use | 209 | 172 bytes: the hash of each key | 0.09 | 21,776 | can be replaced, and there can be several |
| [`nothing-stored`](nothing-stored.wat) | 199 | 104 bytes, the least there is | 0.05 | 21,882 | forever |
| [`whole-key`](whole-key.wat) | 181 | 2,072 bytes: the key | 1.05 | 17,411 | can be replaced |
| [`smallest`](smallest.wat) | 143 | 2,072 bytes: the key | 1.05 | 17,407 | forever |

Costs are what Stellar's own contract host charges for the same payment. On testnet, a payment from `pq` cost 22,951 to an ordinary account and 22,136 to another wallet, because its client declares about twice the instructions that it needs.

- **`nothing-stored`** compares the address that would follow from the key with its own, and the result, 0, is where it looks for the signature. It is also its own maker, so there is no second contract.
- **`whole-key`** has payments that cost a fifth less than those of `pq`, because the key does not have to come along each time. That makes up for its rent from about 180 payments a month.
- **`smallest`** is the smallest one that we found, and its payments cost as little. A key that somebody else has seen, or that is lost, cannot be replaced.

All three use the message as the context of its own signature, because an empty context would cost them 6 bytes. That is allowed, but not every program that signs can do it. `pq` uses signatures as everybody makes them.
