# 19. After a testnet reset

Stellar clears testnet 2 to 4 times a year, at 17:00 UTC, and [says so](https://developers.stellar.org/docs/networks#testnet-and-futurenet-data-reset) at least two weeks before, on its [dashboard](https://dashboard.stellar.org). Every account, contract and ledger is gone then. On 2026-12-24 no date for 2027 was known. The one before was on 2025-12-18.

**How to tell that it happened:** `build/pq` cannot find what came of a payment, the wallet page finds no balance, and the store has a new folder.

**What stays the same:** the network's passphrase, and so the address of every wallet, as long as the maker comes from the same account. Keys still work, but every wallet starts again with only its first one. Money, history and the links in `spec/` to transactions are gone.

## What to do

```
python3 pq/reset.py KEYFILE deploy
```

KEYFILE holds the key of the account that made the maker, `GBU3VYB3TDQXFQZGB5YGIBP4YCHDMZFWVDIY2NSNQO7UVF5DRZPK3VQI`. About ten minutes later the wallet's page works again. Without `deploy` everything happens but the last step. If something goes wrong on the way, run it again. This is what it does:

1. **Finds the store's new folder**, which is named after the day, and puts it into `src/consensus.c`. If it is the one that is there already, testnet was not cleared, and it goes on with step 6.
2. **Compares the validators** with [Stellar's list](https://github.com/stellar/go-stellar-sdk/blob/main/ingest/ledgerbackend/configs/captive-core-testnet.cfg). If their addresses or keys are others now it stops, because everything else rests on them. Look at why, and change `src/consensus.c` by hand.
3. **Creates the maker**, with money from friendbot.
4. **Tests everything** on the new network: `pq/testnet.py` and `token/testnet.py`, which also puts the token's code there.
5. **Tells the page** the new folder, and with `FIRST` in `wallet/worker.js` the ledger before which it has nothing to look for. A number from before the reset would be higher than any new ledger, and the page would find nothing.
6. **Pays for what all wallets share**: the maker, the wallet's code and the token's, for 180 days, which is the most there is.
7. **Puts the wallet's page online.**

Then open the page, create a wallet and pay. Browsers that kept an old wallet start over by themselves. The token's page has nothing to change. Commit the changed files.

## Without a reset

What all wallets share is paid for until ledger 9,547,870, about 23 June 2027. Without it no new wallet or token can be created. Nothing is lost, and a payment brings back what it needs, but it costs more. The same command pays for another 180 days and changes nothing else but this date, here and in the README. So does `build/pq maker KEYFILE 180`, from any account.

## If the key of the maker's account is lost

Nobody loses money, because the account has no power over any wallet. But after a reset the maker cannot be created at its address again. Take a new account: `build/pq keygen NEWFILE`, put the 32 bytes of its public key in `MADE_THE_MAKER` in `pq/pq.c`, and run `pq/reset.py NEWFILE deploy`. Every wallet then has another address, which after a reset costs nothing.

## How sure this is

It was rehearsed on testnet on 2026-12-25, in a copy with an older folder and a new account, which is what a cleared network looks like to it. Friendbot answered with an error at first, which stopped it. Started again it went through, in 11 minutes, and since then it asks friendbot more than once. What could not be rehearsed is a store and an archive that have only just begun.
