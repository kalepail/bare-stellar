# 19. After a testnet reset

Stellar clears testnet 2 to 4 times a year, at 17:00 UTC, and [says so](https://developers.stellar.org/docs/networks#testnet-and-futurenet-data-reset) at least two weeks before, on its [dashboard](https://dashboard.stellar.org). Every account, contract and ledger is gone then. On 2026-12-24 no date for 2027 was known. The one before was on 2025-12-18.

**How to tell that it happened:** `build/pq` cannot find what came of a payment, the wallet page finds no balance, and the store has a new folder.

**What stays the same:** the network's passphrase, and so the address of every wallet, as long as the maker comes from the same account. Keys still work. Money, history and the links in `spec/` to transactions are gone.

## What to do

1. **Find the store's new folder.** It is the last one here, and named after the day:

   ```
   curl -s "https://aws-public-blockchain.s3.us-east-2.amazonaws.com/?list-type=2&prefix=v1.1/stellar/ledgers/testnet/&delimiter=/" | grep -o "testnet/20[0-9-]*"
   ```
2. **Put it in two places:** `store_path` in `src/consensus.c`, and `LEDGERS` in `wallet/worker.js`. Then `./build.sh`.
3. **Check that the validators are still the same three.** Their addresses and keys are in `src/consensus.c`. If `build/pq moved` cannot agree on a ledger, compare them with [Stellar's list](https://github.com/stellar/go/blob/master/ingest/ledgerbackend/configs/captive-core-testnet.cfg).
4. **Give the maker's account money, create the maker, and test everything.** The account is `GBU3VYB3TDQXFQZGB5YGIBP4YCHDMZFWVDIY2NSNQO7UVF5DRZPK3VQI`, and KEYFILE holds its key:

   ```
   curl "https://friendbot.stellar.org/?addr=GBU3VYB3TDQXFQZGB5YGIBP4YCHDMZFWVDIY2NSNQO7UVF5DRZPK3VQI"
   python3 pq/testnet.py KEYFILE        # runs `pq maker` first, then 13 transactions
   python3 token/testnet.py             # needs token/build.sh
   ```
5. **Set `FIRST` in `wallet/worker.js`** to the ledger in which the maker was created, which `pq maker` prints. A number from before the reset is higher than any new ledger, and the page would find nothing.
6. **Build and deploy the page:** `wallet/build.sh`, then `(cd wallet && wrangler deploy)`. Open it, create a wallet, pay. Browsers that kept an old wallet start over by themselves.

The token's page has nothing to change.

## If the key of the maker's account is lost

Nobody loses money, because the account has no power over any wallet. But the maker cannot be created at its address again. Take a new account: `build/pq keygen NEWFILE`, put the 32 bytes of its public key in `MADE_THE_MAKERS` in `pq/pq.c`, and go on with step 4 with that account. Every wallet then has another address, which after a reset costs nothing.

## How sure this is

Nobody has done it on testnet yet. `pq/archival.py` does the main part each time it runs: on a new network of its own, with nothing on it, it creates the maker, a wallet, and pays. It passed on 2026-12-24.
