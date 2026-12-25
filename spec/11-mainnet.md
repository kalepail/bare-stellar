# 11. Mainnet

Tried 2026-12-23, read only. A scratch copy of `src/` was given mainnet's passphrase and validators. It could not sign or send anything. `src/consensus.c` knows only testnet.

## What works

Four consecutive ledgers, 66150540 to 66150543, were followed live. Each needed signed votes from 5 of 6 organizations. Every transaction set (255 to 310 KB) matched its hash, and all four header hashes equal those that SDF's Horizon reports. The outcomes of two transactions in 66150540, one that succeeded and one that failed, were then proven from the archive. Result and fee match Horizon.

The protocol version is 30, as on testnet. The bytes, the handshake, the votes and the archives are the same. What differs: the passphrase, the list of whom to believe, the folder of the ledger files (`spec/18`), and settings that validators vote on. On 2026-12-25 UTC a new contract there had to be paid for 120 days instead of 7, and four accounts were frozen ([spec/04](04-soroban-resources-and-fees.md), sections 2.4 and 5.1). The contract that makes our wallets is not there.

## What does not

**Validators have no room for strangers.** All 18 published validators finished the handshake and then said `peer rejected`. Core does that when its slots for unknown peers are full (`OverlayManagerImpl.cpp:238-276`). Testnet's three have room.

**Other nodes do.** Before refusing, core sends a list of peers. The 18 lists named 727 addresses. Of the first 48 tried, once each, 17 accepted us, 3 were full and 28 did not answer. The four ledgers above came through six of those 17.

This costs no safety. Votes are signed by the validators, sets and headers are checked by hash, so whoever passes them on can only withhold them. It does mean that `client.c` must stop assuming that the peer it talks to is the validator it believes.

## The validators

Each organization's keys were read from `stellar.toml` on its own domain and compared with henyey's list. All 18 agree: SDF, LOBSTR, PublicNode, Creit, Blockdaemon and Franklin Templeton, three each. SatoshiPay is in that list, but its domain publishes no keys, so it was left out.

## Before real money

1. **Relays**: separate "whom we talk to" from "whom we believe". Find peers from the lists, keep several, replace those that go quiet.
2. **Organizations**: 2 of 3 validators in each, then 5 of 6 or 5 of 7 organizations. The trial used one validator per organization.
3. **Submitting through relays** has not been tried on mainnet. Mainnet has fee competition, so the fee must be a choice.
4. **Choosing mainnet** must be explicit, with a limit on the amount and fee.
5. **Outside review** of the cryptography.
