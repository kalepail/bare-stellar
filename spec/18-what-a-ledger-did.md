# 18. What a ledger did, seconds later

How `pq` proves what came of a payment about 7 seconds after it is in a ledger, without RPC, Horizon or Core. Measured 2026-12-24. **Run** means it was tried here, **read** that it was only looked up.

## Where it comes from

Validators do not tell their peers what a transaction did. Two public places publish it:

| | One file for | There after | |
|---|---|---|---|
| History archive (`spec/06`) | 64 ledgers | up to 6 minutes | run by each validator |
| [Amazon's open data](https://registry.opendata.aws/aws-public-blockchain/), "the store" | 1 ledger | about 8 seconds | the SDF exports it with Galexie |

    http://aws-public-blockchain.s3.us-east-2.amazonaws.com/v1.1/stellar/ledgers/
      testnet/2025-12-18/FF9E57FF--6400000-6463999/FF9E0784--6420603.xdr.zst      mainnet: pubnet/ and no date

- 64,000 ledgers to a folder. The hex number is 0xFFFFFFFF minus the first ledger, so **the newest come first in a listing**. Run.
- The date in testnet's path is that of its last reset. After the next one it has to change in `src/consensus.c` and `wallet/worker.js`.
- Plain HTTP, no key, and web pages may read it (`Access-Control-Allow-Origin: *`). A file that is not there yet is a 404. Run.
- A testnet file has 14 to 75 KB, up to 0.8 MB unpacked. Mainnet: 55 to 340 KB, up to 3.6 MB. zstd, one frame. Run.
- When the file is there, over 400 ledgers of each network. **Later ones can come first**: before 16 to 35 of 400, in two samples of each network. So a gap means "not yet". Run.

| Seconds after closing | half | 95% | 99% | latest |
|---|---|---|---|---|
| testnet | 7 | 22 | 23 | 27 |
| mainnet | 9 | 23 | 203 | 288 |

## Why nobody has to trust it

Each step is a SHA-256 of the one after it:

1. Votes of 2 of 3 validators for ledger N+1, which `consensus.c` checks, name its transaction set.
2. That set starts with the hash of the header of ledger N: `anchor()` in `client.c`. Validators keep the sets of the last 12 ledgers (`MAX_SLOTS_TO_REMEMBER` in core), so about 10 can be counted on.
3. The header names the hash of all results of ledger N, `txSetResultHash`: `check_ledger()` in `store.c`. It also names the header before it, so older ledgers are reached one by one.
4. For a contract call that worked, the result is the hash of what it returned and of its events, `InvokeHostFunctionSuccessPreImage`: `each_event()`. XLM moves with a `transfer` event of the XLM contract, so who paid whom and how much is proven too.

**What is not proven** although it is in the file: what the ledger entries were changed to, events of failed calls, and transfers by operations other than contract calls. `pq` does not use those.

`tests/storetest.c` changes every bit of a file and cuts it at every length: it says the same or is refused. `tests/ledgers.py` runs steps 3 and 4 on the newest ledgers of both networks.

## How long it takes

Ten payments between five wallets on wallet.stellar.buzz, seconds after pressing Send, run:

| | half | from | to |
|---|---|---|---|
| in a ledger | 3.5 | 1.1 | 5.9 |
| proven to who paid | 11.0 | 8.4 | 13.2 |
| proven to who was paid | 14.8 | 12.3 | 17.1 |

**Why not faster.** The header's hash is known only once the next ledger is agreed on, 5 to 7 seconds after the payment is in. Validators nominate that ledger only 0.02 seconds before they agree on it, so listening to nominations gains nothing (18 ledgers). An RPC server says "success" after about 2 seconds, but that is its word and no proof. The rest is waiting for the file: an RPC server has the same bytes about 6.5 seconds before the store does, so using one as another untrusted source would save 1.5 to 4 seconds. This project stays without RPC.

## Noticing money

A browser would have to download every ledger. So `wallet/worker.js` reads each one once and publishes, for the last 100, the first 8 characters of the address of every contract whose XLM balance is named in it: 3 to 5 KB, the same for everybody. It unpacks a file with the zstd that Workers have built in, which takes 0.4 ms where `src/zstd.c` takes 1, and keeps nothing. What it says is only a hint: the browser then proves the ledger itself with `pq moved`. It can hide money, by leaving a wallet out, but not invent any.
