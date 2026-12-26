# 19. After a testnet reset

Stellar clears testnet 2 to 4 times a year, at 17:00 UTC, and [says so](https://developers.stellar.org/docs/networks#testnet-and-futurenet-data-reset) at least two weeks before, on its [dashboard](https://dashboard.stellar.org). Every account, contract and ledger is gone then. On 2026-12-24 no date for 2027 was known. The one before was on 2025-12-18.

**How to tell that it happened:** `build/pq` cannot find what came of a payment, the wallet page finds no balance, and the store has a new folder.

**What stays the same:** the network's passphrase, the contract code of the wallet, the maker and the token, and Stellar's own asset addresses (such as XLM and USDC). Money, history, nonces and the links in `spec/` to transactions are gone.

**Why all addresses are new:** a wallet's signed authorization names the network, the wallet address, a nonce, an expiration ledger and the call. After a reset every nonce is gone while the passphrase stays the same, so what was signed before a reset is good again at the same address with the same key. To stop that, the maker comes from a new account after every reset, so the maker and every wallet (and every wallet's own token) have new addresses. Nobody should send to old addresses.

## What to do

```
build/pq keygen KEYFILE
python3 pq/reset.py KEYFILE deploy
```

Make a new account first. `reset.py` stops if `KEYFILE` is the account that is committed in `pq/pq.c`, and puts the new account's public key into `MADE_THE_MAKER` in `pq/pq.c`. About ten minutes later the wallet's page works again. Without `deploy` everything happens but the last step. If something goes wrong on the way, run it again with the same `KEYFILE`. This is what it does:

1. **Finds the store's new folder**, which is named after the day, and puts it into `src/consensus.c`. If it is the one that is there already, testnet was not cleared, and it goes on with step 6.
2. **Compares the validators** with [Stellar's list](https://github.com/stellar/go-stellar-sdk/blob/main/ingest/ledgerbackend/configs/captive-core-testnet.cfg). If their addresses or keys are others now it stops, because everything else rests on them. Look at why, and change `src/consensus.c` by hand.
3. **Rotates the maker's account** in `pq/pq.c`, rebuilds, and **creates the maker** with money from friendbot.
4. **Tests everything** on the new network with `pq/testnet.py`, which also puts the token's code there.
5. **Tells the page** the new folder, and with `FIRST` in `wallet/worker.js` the ledger before which it has nothing to look for. A number from before the reset would be higher than any new ledger, and the page would find nothing.
6. **Pays for what all wallets share**: the maker, the wallet's code and the token's, for 180 days, which is the most there is.
7. **Puts the wallet's page online.**

Then open the page, create a wallet and pay. Browsers that kept an old wallet stop and say why, leaving Copy and Remove to the owner. The token's page has nothing to change. Commit the changed files.

## Soroswap

`pq swap` and the page's link to swap for test USDC need Soroswap's contracts, which are gone after a reset too. Its team puts them back at other addresses, last time five days later. Until then the button takes a small fee and does nothing else, and `pq/testnet.py` leaves the swap out and says so. When [their list](https://github.com/soroswap/core/blob/main/public/testnet.contracts.json) has the new ones:

1. Put the router's address and the two hashes, of the router and the pair, into `ROUTER`, `ROUTER_CODE` and `POOL_CODE` in `pq/pq.c`, and into `SOROSWAP` in `pq/test.py`. If the code has another size, change `SWAP_BYTES`.
2. Ask the factory in that list for the pool, with `get_pair` and the addresses of XLM and USDC, which stay the same. It goes into `POOL` in `pq/pq.c` and in `wallet/public/app.js`, and into `SOROSWAP`. There has to be some USDC in it, and at least 10 for 50 XLM.
3. Run `./build.sh`, `pq/test.py client`, `pq/testnet.py`, `wallet/build.sh` and `tests/page.mjs`, and deploy the page.

## Without a reset

What all wallets share is paid for until ledger 9,550,367, about 23 June 2027. After that it is archived. Nothing is lost, and the next payment or new wallet brings back what it needs, but that one costs more. Running `python3 pq/reset.py KEYFILE` with any funded key file pays for another 180 days and changes nothing else but this date, here and in the README. So does `build/pq maker KEYFILE 180`, from any account.

## How sure this is

It was rehearsed on testnet on 2026-12-25, in a copy with an older folder and a new account, which is what a cleared network looks like to it. Friendbot answered with an error at first, which stopped it. Started again it went through, in 11 minutes, and since then it asks friendbot more than once. What could not be rehearsed is a store and an archive that have only just begun.
