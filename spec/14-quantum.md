# Quantum computers

A large enough quantum computer can work out an Ed25519 private key from the public one. Nobody is known to have one. An account's address *is* its public key, so on the day somebody does, every ordinary Stellar account is open to them, and so is every wallet that asks such an account for permission. This is what that means for each part of this project, what is done about it, and what only Stellar can do. 2026-12-24.

The wallet that is used today is in [`pq/`](../pq), and [spec/17](17-pq.md) describes it. Three others are described here, because they answer questions that it leaves open. They are in [`legacy/`](../legacy/), have no client any more, and are only there to be read: `hash`, `lattice`, and an earlier `pq` with 207 bytes.

## In short

- **What is in a `pq` wallet does not depend on Ed25519.** It wants an ML-DSA-65 signature and nothing else. If ML-DSA is broken, it is open.
- **`hash` depends on SHA-256 alone**, which every address and every ledger on Stellar relies on already. It is the one to bring back if ML-DSA falls, or for money that stays for many years. It has five times the code, and a payment costs two thirds more.
- **Whatever obeys an ordinary account is as unsafe as that account.** One of these wallets as the owner is safe, and it can own anything an account can.
- **The network itself is not safe yet.** Fees are still paid from an ordinary account, and validators still sign with Ed25519. Only Stellar can change that.

## What relies on Ed25519, and what happens when it falls

| | Then | Who can fix it |
|---|---|---|
| Money in an ordinary account | is gone | Stellar. Until then, move it to a wallet |
| `wallet`, `small`, `purse`, `owned`, `account` in `legacy/`, with an account as the owner | is gone too | Take `pq` |
| `once` in `legacy/` | is unsafe while it is used: the money is there before the contract is | Do not use it any more |
| The token, and `coin`, `vault`, `pool`, `batch` in `legacy/` | Each user's part is as safe as that user. Whoever breaks the key of a token's admin can mint | Nothing to fix |
| The account that sends a transaction and pays its fee | can be emptied. With `pq`, `hash` and `lattice` that costs you the fees in it. The wallet does not need that account | Stellar. Any other account can send for you |
| Validators' votes, in `consensus.c` | Somebody could show you a false history. They still cannot make a wallet agree to anything | Stellar |
| The connection to a validator, in `overlay.c` | Somebody in between could change or withhold messages, as an internet provider can already withhold them. It is not encrypted, so there is no secret in it to collect today and read later | Stellar |
| Addresses, ledger hashes, archives | SHA-256. A quantum computer makes it weaker, not weak | Nothing to fix |

**Do not wait for the day.** On that day everybody moves at once, and fees are paid from accounts that are being emptied.

## What only Stellar can do

[Stellar's plan](https://stellar.org/quantum-readiness) has three stages:

1. **Contracts can check ML-DSA.** On mainnet since November 2026, with protocol 30. `pq` uses it.
2. **Ordinary accounts can add an ML-DSA key** and keep their address. Planned for the first quarter of 2027. An account will be able to ask for ML-DSA and Ed25519 together. This is also what fees need.
3. **Ed25519 can be retired.** To be ready in the second quarter of 2027, and to be done only if it is needed.

There is no date for validators' votes or for the connections between them. Among what was published by 2026-12-24:

- [CAP-91](https://github.com/stellar/stellar-protocol/blob/master/core/cap-0091.md), a draft of 14 December, prepares for stage 2. With it a signature on a transaction names its whole key, where today it has only 4 bytes to recognize it by. It adds no ML-DSA keys yet.
- Discussions about [how to write such a key as text](https://github.com/orgs/stellar/discussions/2083) and about [validators](https://github.com/orgs/stellar/discussions/2084).
- A discussion about [one standard context](https://github.com/orgs/stellar/discussions/2091) for ML-DSA signatures that contracts check. The contracts here want an empty one. The wallet in `pq/` stores the context for each key, so its code could take another. Its client could not.

When accounts can have such keys, `tx_sign` in `src/tx.c` is the place to change. For validators it is where `src/consensus.c` and `src/overlay.c` call `ed25519_verify`.

## Is ML-DSA alone enough?

Stellar has it built in, and its own developers recommend level 65 or higher. But in November 2026 a new quantum attack on structured lattices was published. It is not practical against ML-DSA, and NIST, the NCSC and others say to keep using it. It is a reminder that this kind of mathematics is young. There are two answers. `lattice` adds Ed25519, so that a weakness found with ordinary computers is not enough. That does not help against a quantum computer that breaks both. `hash` does, because it does not use that mathematics at all.

## `pq` with 207 bytes

[This one](../legacy/lang/wire/pq.wire) wants one signature, ML-DSA-65, as the wallet in `pq/` does. But it stores nothing, so its key can never be replaced, and it is its own maker. A payment costs 22,185 stroops, in a transaction of 6,300 bytes.

- **It is its own maker** ([why there is one](#who-creates-them)). The first instance has the hash of this code as its salt, so it can create this code and no other. It creates all the wallets, with the hash of the key as the salt. On testnet, code, maker and first wallet took 1.00 million stroops together. `maker` and `lattice` took 1.76 million.
- **Nowhere does it ask whether two addresses are equal.** The key, the creator and the signature come in a map, under false, true and void. Comparing the two addresses gives 0, 1 or -1, and that is what the key is looked up under. 0 is false, where the key is. 1 is true, where an address is, and an address is not a key. -1 is not a value at all. So with a wrong address there is nothing to check the signature with, and everything stops.

Smaller ones that store the key, with cheaper payments and more rent, are in [`pq/examples/`](../pq/examples/README.md).

## `hash` and `lattice`

| | [`hash`](../legacy/lang/wire/hash.wire) | [`lattice`](../legacy/lang/wire/legacy/lattice.wire) |
|---|---|---|
| Signature | SLH-DSA-SHA2-128s (FIPS 205) | ML-DSA-65 (FIPS 204) and Ed25519. Both have to be right |
| Falls if | SHA-256 does | both ML-DSA and Ed25519 do |
| Code | 1,025 bytes | 230 bytes |
| Stores | nothing | nothing |
| One payment | 36,769 stroops | 22,611 stroops |
| Transaction | 8,896 bytes | 6,392 bytes |
| Instructions, of 400 million allowed | 31 million | 4 million |
| Signing | about a second | at once |

For comparison, a payment costs 22,951 stroops from the wallet in `pq/`, and from the older wallets that obey an account 7,258 (`wallet`) and 10,360 (`small`). 10 million stroops are 1 XLM, so the dearest of these is under half a hundredth of an XLM.

Both work the same way. The address of a contract is a hash of who created it and of 32 bytes they choose, the salt. Here the salt is the public key, or for `lattice` the hash of both keys. So the address already says whose it is, and nothing has to be stored: whoever signs brings the key, and the contract checks that key and creator lead to its own address. Bringing a different key means having a different address.

**Why does `hash` need a kilobyte of code?** Stellar has no built-in check for this signature, so the contract does it: about 2,100 hashes along a path that the signature lays out. Two things keep that cheap. The code keeps what it hashes in memory and changes only the bytes that differ from one hash to the next, so each takes three calls to the host. And one signature takes up to a quarter more work to check than another, so the client in `legacy/src/pq.c` signs again until it has one of the third that take the least.

**Why ask for the account's Ed25519 signature in `lattice`, and not simply for the account's agreement?** Because an account's owner can change which keys it takes. After its key is broken, that is somebody else, and they could lock you out.

Two tricks would make `lattice` smaller. Adding the result of a comparison to the key saves 2 bytes, but it is only safe because of how the host numbers its types. Using the Ed25519 key as the signature's context saves 4, but then other programs' signatures would no longer do.

There are two variants:

| | Bytes | Million instructions | |
|---|---|---|---|
| [`hash-small`](../legacy/lang/wire/variants/hash-small.wire) | **983** | 32.9, and 31.0 for `hash` | The smallest we know that needs nothing but SHA-256 |
| [`lattice-only`](../legacy/lang/wire/legacy/lattice-only.wire) | **193** | 4 | ML-DSA-65 without Ed25519. It needs `maker`, so together they are larger than `pq` |

## Who creates them

An address says who created the contract, but not what code it has. If your account created your wallet, then whoever breaks that account's key could be faster and put their own code at the address, and wait for the money. So no account does it. Another contract does, the maker. For the wallet in `pq/` that is [`maker.wat`](../pq/maker.wat), which creates any contract at an address that stands for its code and for what its constructor gets. For `hash` and `lattice` it is [`maker`](../legacy/lang/wire/maker.wire), 99 bytes, which can create one kind of contract and no other:

```
pub "" by code salt = create (id by code) code salt
```

There is one of these for each kind of wallet, and its own salt is the hash of that wallet's code. When it is asked to create something, it works out the address that a maker of *that* code would have, and creates in that address's name. The network only lets it do so if the address is its own. It belongs to nobody, stores nothing and cannot be changed. Three things follow, for both makers:

- **A wallet's address now stands for its code as well as its key.** Nobody can put anything else there.
- **Money can arrive before the wallet exists.** The address can be worked out without a network. Anybody may create the wallet later, for you or for themselves, and it comes out the same.
- **New code means a new address.** A later version of a wallet is a different wallet.

All of this is true once the maker is there. An account has to create it, and until then that account could put something else at its address. On testnet the makers are there, and the account has no power over them any more. After testnet is reset, on another network, or for a new version of a wallet, the maker comes first, and only then is it safe to send money ahead.

**Look at the maker itself, not only at what it does.** Since protocol 28 a contract's code can be a reference that somebody can change later. The account could create a maker like that, at the right address, with the right code today and other code tomorrow. So its instance has to say that it is ordinary wasm with the hash of the maker's code. Then it is for good, because no maker can change itself. These three on testnet say so: `CB52HKLATGZJVPEQOSNDHSAK3D4ENC46THZKCVNS375RINKHW2LW7BS3` for `pq` with 207 bytes, which is its own maker, `CAIZANMJ33WIPHTHDITVWHB6KV3IQIAJ4QFPAUQVBSLR5HRJBONYYEMY` for `lattice`, `CDG26N43SMKE4ZOJMNOTHHI3SOSUYLINTXTLJAD2GVFDESYUXOHJWTBO` for `hash`.

If a maker's rent runs out it is archived like anything else, and can be brought back unchanged. Wallets that exist do not need it.

## Keys

The secrets for all three signatures are made from the same 32 bytes, the secret in the key file:

| | |
|---|---|
| Ed25519 | as every Stellar account does it |
| ML-DSA-65 | seed = HMAC-SHA-256(secret, "bare ML-DSA-65") |
| SLH-DSA | the two secret parts = HMAC-SHA-256(secret, "bare SLH-DSA-SHA2-128s"), the public seed = the first half of HMAC-SHA-256(secret, "bare SLH-DSA-SHA2-128s public") |

Breaking Ed25519 gives an attacker a number that was made from those bytes with SHA-512. It does not give them the bytes, so the other two stay secret.

What is signed is what Stellar gives every contract to check: a hash of the network, a number that works once, the last ledger, the wallet's own address, and the exact call with all its arguments. The wallet's address is in it because these permissions are of the newer kind, `ADDRESS_V2`. So a signature works once, for one call, for one wallet, on one network.

**Do not sign the older kind of permission with these keys.** It leaves the wallet's address out, so if one key has two wallets, what is signed for one could be used at the other. The same key file gives the same ML-DSA key to the wallet in `pq/`, to the one with 207 bytes and to `lattice`. The clients here only sign the newer kind.

Signatures are of the standard kind with an empty context, so any other program can make them too. OpenSSL's are accepted. In a `hash` signature the public key goes after the first 16 bytes, because the contract hashes them in that order.

## What a client of such a wallet has to see to

- **Anybody who sees what you signed can send it too**, until it expires. It counts once, and does only what you signed. But if theirs is first, the payment is made and your own transaction fails. So a client has to wait until the permission has expired, and say so if somebody else used it. Whoever stops it before that has to look at the wallet before paying again.
- **A payment must not get a second permission while the first is still good.** When a transaction has to be built again, it needs the same number in its permission. So a request has one number for each window of 8 ledgers, and a permission ends before the next window begins.
- **That number must not come from the sequence number of the account that sends.** Two accounts that pay from one wallet at the same moment can have the same one, and the network takes a number once, so the second payment is refused.
- **The owner's secret has to be in the number.** Without it, anybody could work out the number of a payment they expect, send junk with it, and the client would refuse to pay. Somebody who sees a permission can still do that to this one, or simply send it.
- **A client has to recognize its own earlier try.** If a payment was interrupted and is repeated, the first one may still be included, and that is not somebody else.
- **After losing the network it has to say until when the payment can still be included**, and that one should look first. "Try again" is bad advice as long as the first try is open.
- **Prices can change.** Validators vote on what instructions cost, and a transaction says beforehand how many it needs. With too few it fails, moves nothing and still costs its fee. No validator tells a client the price, and the measurements in the public ledger files are not covered by what validators sign. But that a call failed for this reason is. So `ASK_WORK` in `pq/pq.c` is only a first guess, twice what it takes today, which costs 945 stroops more a payment. If a payment is proven to have failed because of it, `deliver()` waits until the permission has expired and sends it again with twice as much, up to three times. The numbers in `legacy/src/pq.c` leave about 6% and have to be raised by hand.

`src/client.c`, `src/run.c` and `pq/pq.c` do all of this for the wallet in `pq/`.

## Tests

| | |
|---|---|
| ML-DSA-65 in C (`tests/mldsatest.c`, `tests/mldsa.py`) | NIST's and Wycheproof's vectors, 10,000 more keys and signatures against a published hash, and OpenSSL in both directions |
| SLH-DSA in C (`legacy/src/slhdsa.c`) | No test of its own in this repository. The contract `hash` accepts its signatures and OpenSSL's |
| The contracts in Stellar's own host (`legacy/tests/pqwallets.py`) | 2,000 damaged signatures for each, another key, used signatures, signatures for something else, and OpenSSL's as well as ours. For `pq` also 17 other ways to put the map together, a signature with a context, and the first instance used as a wallet |
| One changed bit in each of the 7,888 bytes of a `hash` signature | All refused |
| Every byte of `pq`, `hash` and `maker`, one more and one less | 2,662 changes. The tests notice every one to `pq`, and all but 62 to the others, and each of those was looked at: it changes nothing, or something that cannot matter |
| With other contracts (`legacy/tests/examples.py`) | Deposits, swaps, tokens and batches from both, and both as the owners of other wallets and of a pool |
| Paying twice (`legacy/tests/seqtest.c`, `legacy/tests/liars.c`) | 300,000 games against somebody who holds every permission, and the client itself against somebody who sends ours before, with, or after us |
| Real consensus (`legacy/tests/archival.py`) | The whole client against Stellar Core: created, archived, brought back, paid from, and two accounts sending for one wallet at once, two payments and the same one |
| Reviews | By AI models. Nobody outside of this project has reviewed any of it |

The tests in `legacy/` are not run any more. What tests the wallet in `pq/` is in [spec/17](17-pq.md#what-was-tried-against-it).

## Live on testnet

2026-12-23 and 24, in UTC, with XLM unless it says otherwise. Every one of these transactions was looked up on Stellar's own server on 2026-12-24 and did what its row says. The wallets in `pq/` are in [spec/17](17-pq.md#on-testnet). First [`pq`, 207 bytes](https://stellar.expert/explorer/testnet/contract/CDRD6VO7K76OHMOABYHGGRH46H5KHPLTJYNASVKJTCWT5SPJG6OGSRNK):

| | Ledger | Fee in stroops |
|---|---|---|
| Its code, then the first instance, which creates the others | [6409698](https://stellar.expert/explorer/testnet/tx/d9641bdb472679a20196b761f4835bbede53078829d0e5d9fb8c8ebb6cef522c), [6409700](https://stellar.expert/explorer/testnet/tx/1bf0ecfcdb1edfb0f7fb1428be669348763476fa3f3551d1a53a2480750000d6) | 969,257, once for everybody, and 15,976 |
| Money arrives before the wallet exists | [6409702](https://stellar.expert/explorer/testnet/tx/a4052b2a651e43cb451c9d4df875b2bfc33721c3a4091c7ae92fd92eeff57e0f) | 101,227, mostly rent for the first balance |
| Another account creates it | [6409704](https://stellar.expert/explorer/testnet/tx/bc1fac9357d96a892edfd7e8cbcf5b841cf04bd58564c92e62f3f435a4398147) | 14,850 |
| It pays | [6409706](https://stellar.expert/explorer/testnet/tx/f374b3f682ff2f03f923f98f460718ac16c6a41670ae335f662ce4e84f787b1b) | 22,185 |
| Another account sends a payment for it | [6409714](https://stellar.expert/explorer/testnet/tx/d5ee51621a2b2e3867b7d30f94bf11f2047ba676b6a2c0ebd7a571784592767c) | 22,185 |
| A stranger tries to take from it | [6409720](https://stellar.expert/explorer/testnet/tx/bfbdcb62108a4cc1ff7640d239200e8f9a968a41be0845a6fce8161a089fd740) | refused |

The others are [`hash`](https://stellar.expert/explorer/testnet/contract/CBYSZZKGBJV3RXR5OZFXNFXKXVWX4MCQDYMM6PHCJD45KXB6XLUV2HYY) and [`lattice`](https://stellar.expert/explorer/testnet/contract/CDW3OGA32EJJH6MVX3PGEKIB3PKW2C2DSZIKWD3W2NEUFRHDNYLFDQRI).

| | Ledger | Fee in stroops |
|---|---|---|
| The maker's code, then one maker for each | [6408692](https://stellar.expert/explorer/testnet/tx/92286d29abf7af71d12c9c8fd7776aefd3060f44224b4d9f4956b7c4967f5b68), [6408694](https://stellar.expert/explorer/testnet/tx/ca72516029b64eb0948f67001c278ab1d1a46d8519f7a2e51107cc04754a9b07), [6408696](https://stellar.expert/explorer/testnet/tx/cf4075540145cfe8489ecc5de067f25f40a36aca312284826144bf92ed2d8d12) | 707,225, once for everybody. Then 15,976 each |
| Money arrives before the wallets exist | [6408698](https://stellar.expert/explorer/testnet/tx/29bd7d9aa9d634fbe4c0dbc475fa44df4aeffd72b9e4fed851c79ab06e2befc9), [6408700](https://stellar.expert/explorer/testnet/tx/36d11b4c4c0ce63f4682575fea67ecb78c74679d84fd2d5ffbd5d5cddf19ce28) | 101,227 each, mostly rent for the first balance |
| Another account creates `lattice` and `hash` | [6408703](https://stellar.expert/explorer/testnet/tx/4a6bdb5397510e85a5a2644c744e26f779ba5cea7450fbe48ef6a8a67f6e7911), [6408706](https://stellar.expert/explorer/testnet/tx/02d7e123bac91cfc8028bda1e18d4433bdcd25e458fd6790569d412fc309e0d2) | 14,928 each. Their code, once for everybody: 1,017,517 and 1,828,987 |
| `lattice` pays | [6408709](https://stellar.expert/explorer/testnet/tx/5fa8f46f31c18e3f87a3b366fbfc80caa4bee1a71802937f5aa42fbb5b174b12) | 22,611 |
| `hash` pays | [6408713](https://stellar.expert/explorer/testnet/tx/e510c0b5429d12a3b43459586288abf2240343125f9c0bdbb9498997fd1430eb) | 36,769 |
| Two accounts pay from `lattice` in the same ledger | [6408737](https://stellar.expert/explorer/testnet/tx/1fc6fa196a0489585f036d9adf7519297f6a6beceeea69d0a6af1e0346aa4fbb), [6408737](https://stellar.expert/explorer/testnet/tx/fd1961d000293e620a3d3f52030e498ac91a8d9c006fd31fc3ef891e04a261b9) | 22,611 each |
| The same payment from `lattice`, sent by two accounts in the same ledger | [6409185](https://stellar.expert/explorer/testnet/tx/9782d2db94ef472becab073f325983ce6440723e37af38d071c80cb93ccec5ed), [6409185](https://stellar.expert/explorer/testnet/tx/bacf729ae8240eebc34e4f10c51334fe32947f681df4e089aa4bb408d960829c) | 22,611, and 20,850 for the one that was refused |
| The same from `hash` | [6409343](https://stellar.expert/explorer/testnet/tx/8f36a61786fd624e23c0520f4280bdd0722a56bec2582bb4fe318d774e5bf73e), [6409343](https://stellar.expert/explorer/testnet/tx/e7ddfb60345c49094296f42ca3fa23e719362e2b9bc7b1eb390e7267573538ee) | 36,769, and 35,008 for the one that was refused |
| A payment from `lattice` is interrupted, and repeated before it is included: one payment | [6409369](https://stellar.expert/explorer/testnet/tx/6810f16f6fada52ce994e2e3b2876540eedba1fb816f5b69979986b13eb5195e) | 22,611 |
| Another account pays from `hash` | [6408741](https://stellar.expert/explorer/testnet/tx/3c3daba753bcc5ca1c9947cef1798c1dcb0bc58185e98bcd9cd548083dc85a1b) | 36,769 |
| `hash` deposits in the vault, and takes some out | [6408760](https://stellar.expert/explorer/testnet/tx/7a85c6fb492abc0aa422f757e6ca1c4f12c4672c0e1c9fe2546f4ed93aabdb03), [6408766](https://stellar.expert/explorer/testnet/tx/834f5abcd82b1742b721e14571260ea9997e9be12ac1163609ce449ade5cc7be) | 51,464 and 38,567 |
| `lattice` swaps XLM for coins in the pool | [6408762](https://stellar.expert/explorer/testnet/tx/09fc5486512273b1cb4c15454932d833bbe636c3d6840b22c4048171860779a5) | 39,245 |
| A stranger tries to take from `hash` | [6408764](https://stellar.expert/explorer/testnet/tx/601547c9203b99104e4dd26b7b9b57c31c1ac549496d40280ca0ad21577cbda7) | refused |
| `lattice` receives an asset we issued, pays `hash` with it, and gets some back | [6408824](https://stellar.expert/explorer/testnet/tx/5bef3f807034ab1d327c942300e899435be5ebe8b4ba28f72f36756c05ce01ef), [6408826](https://stellar.expert/explorer/testnet/tx/c988e65fd1ceac358116a8f763c6f4c6d61088657be7d250a77f53bc8a0ef595), [6408828](https://stellar.expert/explorer/testnet/tx/0c97b7d9ffa36597a190cb933521c7cb526a01bc54eba738b9ce79e2efb018a0) | 102,323, 119,894, 37,072. The first two are mostly rent for a first balance |
| A stranger tries to take that | [6408830](https://stellar.expert/explorer/testnet/tx/e66f946d2a234fb6f3541801b5d22a836dbfdc7a7730912998d29a8d09fb9a97) | refused |
| The compiler on testnet compiles `hash`, `lattice` and `maker`, to the same bytes | [6408837](https://stellar.expert/explorer/testnet/tx/b7a34ab8626d3702b551fa98add5e6f2f12aaffabbe44e9b53a44d69ad8be5f4), [6408839](https://stellar.expert/explorer/testnet/tx/2ce70221143ed05982458245d64f0dedadd48d49081b786a76a96019dd79227e), [6408841](https://stellar.expert/explorer/testnet/tx/976e53215b83dbf30ae6091025c606f0780c3230e5c77a53d8e7911bd23a4015) | 40,514, 10,751, 9,593 |

`hash`, `lattice` and their makers are paid for until June 2027. 180 days cost 4.6 XLM for `hash` and 2.6 for `lattice`, nearly all of it for code that every wallet of that kind shares. `pq` with 207 bytes is paid for until about the end of 2026. Then it is archived, and anybody can bring it back.

## Sources

[CAP-87, ML-DSA in contracts](https://github.com/stellar/stellar-protocol/blob/master/core/cap-0087.md) · [CAP-91, signatures that name their key](https://github.com/stellar/stellar-protocol/blob/master/core/cap-0091.md), a draft · [Stellar's quantum plan](https://stellar.org/quantum-readiness) and [its latest update](https://stellar.org/blog/foundation-news/stellars-quantum-preparedness-update) · [Stellar on choosing an ML-DSA setup](https://developers.stellar.org/docs/build/quantum-readiness/choosing-a-setup) · [FIPS 204](https://csrc.nist.gov/pubs/fips/204/final) and [FIPS 205](https://csrc.nist.gov/pubs/fips/205/final) · [NIST](https://www.nist.gov/pqc/nist-statement-implications-recent-research-cryptographic-security), [NCSC](https://www.ncsc.gov.uk/news/ncsc-statement-on-recent-post-quantum-cryptography-research) and [Trail of Bits](https://blog.trailofbits.com/2026/12/01/answering-your-questions-about-anthropics-lattice-cryptography-results/) on the new attack · [ANSSI on using two kinds together](https://cyber.gouv.fr/en/publications/anssi-views-post-quantum-cryptography-transition)
