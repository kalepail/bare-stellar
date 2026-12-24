# Quantum computers

**Legacy, since 2026-12-24.** This was written when one client, `bare`, knew several wallets. Of those only `pq` is left, and `hash`, `lattice` and `bare` itself are in [`legacy/`](../legacy/). What is said here about quantum computers, keys and Stellar still holds; the commands do not. What is used today is in [spec/17](17-pq.md).

A large enough quantum computer can work out an Ed25519 private key from the public one. Nobody has one today. An account's address *is* its public key, so on the day somebody does, every ordinary Stellar account is open to them, and so is every wallet that asks such an account for permission. This is what that means for each part of this project, what is done about it, and what only Stellar can do. 2026-12-23.

## In short

- **`pq` and `hash` are two wallets that stay safe, without Ed25519.** `bare` creates them, pays from them, renews them, and signs with them for any other contract. `lattice` was a third, but it needs Ed25519 as well, so it is legacy: `bare` knew it up to version `8cac4b0`, and what is said about it here is about that. Nothing they need comes from anybody else's code.
- **For money that stays, take `hash`.** All it relies on is SHA-256, which every address and every ledger on Stellar relies on already. **For everything else take `pq`**, which is what `bare wallet` creates: a fifth of the code, and cheaper to use.
- **The other wallets are as safe as their owner.** An ordinary account as the owner is not. One of the three above is, and it can own anything an account can.
- **Neither language needed changing for safety.** They contain no cryptography. Wire got memory, because the `hash` wallet runs faster with it.
- **The network itself is not safe yet.** Fees are still paid from an ordinary account, and validators still sign with Ed25519. Only Stellar can change that.

## What relies on Ed25519, and what happens when it falls

| | Then | Who can fix it |
|---|---|---|
| Money in an ordinary account | is gone | Stellar. Until then, move it to a wallet |
| `wallet`, `small`, `purse`, `owned`, `account` with an account as the owner | is gone too | Take `pq` or `hash` |
| `once` | is unsafe while it is used: the money is there before the contract is | Do not use it any more |
| `coin`, `vault`, `pool`, `batch`, and anything in `.cable` | Each user's part is as safe as that user | Nothing to fix |
| The account that sends a transaction and pays its fee | can be emptied. With `pq`, `hash` and `lattice` that costs you the fees in it. The wallet does not need that account | Stellar. Any other account can send for you |
| Validators' votes, in `consensus.c` | Somebody could show you a false history. They still cannot make a wallet agree to anything | Stellar |
| The connection to a validator, in `overlay.c` | Somebody in between could change or withhold messages, as an internet provider can already withhold them. It is not encrypted, so there is no secret in it to collect today and read later | Stellar |
| Addresses, ledger hashes, archives | SHA-256. A quantum computer makes it weaker, not weak | Nothing to fix |

## `pq`, the default

[207 bytes](../legacy/lang/wire/pq.wire), and one contract where the other two need two. It wants one signature, ML-DSA-65, stores nothing, and does everything the others do. A payment costs 22,185 stroops, in a transaction of 6,300 bytes.

- **It is its own maker** ([why there is one](#who-creates-them)). The first instance has the hash of this code as its salt, so it can create this code and no other. It creates all the wallets, with the hash of the key as the salt. On testnet, code, maker and first wallet took 1.00 million stroops together. `maker` and `lattice` took 1.76 million.
- **Nowhere does it ask whether two addresses are equal.** The key, the creator and the signature come in a map, under false, true and void. Comparing the two addresses gives 0, 1 or -1, and that is what the key is looked up under. 0 is false, where the key is. 1 is true, where an address is, and an address is not a key. -1 is not a value at all. So with a wrong address there is nothing to check the signature with, and everything stops.
- **If ML-DSA is broken, it is open.** Nothing else protects it. See below why that is not only theory, and take `hash` for money that stays for years.

**What else was tried.** Storing the key makes the contract 121 to 153 bytes and each payment 4,400 stroops cheaper, but every wallet then pays rent for 2,000 bytes more. That is only worth it above 6 to 13 payments a day, depending on the price of rent. ML-DSA-44 saves about 3,600 a payment, and Stellar recommends more than that. Signing with a context saves 6 bytes, and then ordinary signatures would no longer do. The idea of one contract for both is from OpenAI's Astra, at 216 bytes.

## `hash` and `lattice`

| | [`hash`](../legacy/lang/wire/hash.wire) | [`lattice`](../legacy/lang/wire/legacy/lattice.wire), legacy |
|---|---|---|
| Signature | SLH-DSA-SHA2-128s (FIPS 205) | ML-DSA-65 (FIPS 204) and Ed25519. Both have to be right |
| Falls if | SHA-256 does | both ML-DSA and Ed25519 do |
| Code | 1,025 bytes | 230 bytes |
| Stores | nothing | nothing |
| One payment | 36,769 stroops | 22,611 stroops |
| Transaction | 8,896 bytes | 6,392 bytes |
| Instructions, of 400 million allowed | 31 million | 4 million |
| Signing | about a second | at once |
| Until it is final | up to 40 seconds | the same |

For comparison, a payment costs 7,258 stroops from `wallet` and 10,360 from `small`. 10 million stroops are 1 XLM, so the dearest of these is under half a hundredth of an XLM.

Both work the same way. The address of a contract is a hash of who created it and of 32 bytes they choose, the salt. Here the salt is the public key, or for `lattice` the hash of both keys. So the address already says whose it is, and nothing has to be stored: whoever signs brings the key, and the contract checks that key and creator lead to its own address. Bringing a different key means having a different address.

**What speaks against ML-DSA alone, as in `pq`?** Stellar has it built in, and its own developers recommend level 65 or higher. But in November 2026 a new quantum attack on structured lattices was published. It is not practical against ML-DSA, and NIST, the NCSC and others say to keep using it. It is a reminder that this kind of mathematics is young. Two answers follow. `lattice` adds Ed25519, so that a weakness found with ordinary computers is not enough. That does not help against a quantum computer that breaks both. `hash` does, because it does not use that mathematics at all.

**Why does `hash` need a kilobyte of code?** Stellar has no built-in check for this signature, so the contract does it: about 2,100 hashes along a path that the signature lays out. Two things keep that cheap. The code keeps what it hashes in memory and changes only the bytes that differ from one hash to the next, so each takes three calls to the host. And one signature takes up to a quarter more work to check than another, so `bare` signs again until it has one of the third that take the least.

**Why ask for the account's Ed25519 signature in `lattice`, and not simply for the account's agreement?** Because an account's owner can change which keys it takes. After its key is broken, that is somebody else, and they could lock you out.

## Who creates them

An address says who created the contract, but not what code it has. If your account created your wallet, then whoever breaks that account's key could be faster and put their own code at the address, and wait for the money. So no account does it. A third contract does, [`maker`](../legacy/lang/wire/maker.wire), 99 bytes:

```
pub "" by code salt = create (id by code) code salt
```

There is one for each kind of wallet, and its own salt is the hash of that wallet's code. When it is asked to create something, it works out the address that a maker of *that* code would have, and creates in that address's name. The network only lets it do so if the address is its own. So it can create one kind of contract and no other. It belongs to nobody, stores nothing and cannot be changed. Three things follow:

- **A wallet's address now stands for its code as well as its key.** Nobody can put anything else there.
- **Money can arrive before the wallet exists.** `bare address keys/me hash` says where, without a network. Anybody may create the wallet later, for you or for themselves, and it comes out the same.
- **New code means a new address.** A later version of `hash` would be a different wallet.

All of this is true once the maker is there. An account has to create it, and until then that account could put something else at its address. On testnet the makers are there, [proven from the archive](#live-on-testnet), and the account has no power over them any more. After testnet is reset, on another network, or for a new version of a wallet, the maker comes first, and only then is it safe to send money ahead. `bare` does not check this.

**Look at the maker itself, not only at what it does.** Since protocol 28 a contract's code can be a reference that somebody can change later. The account could create a maker like that, at the right address, with the right code today and other code tomorrow. So its instance has to say that it is ordinary wasm with the hash of `maker`, or of `pq`. Then it is for good, because neither can change itself. All three on testnet say so: `CB52HKLATGZJVPEQOSNDHSAK3D4ENC46THZKCVNS375RINKHW2LW7BS3` for `pq`, `CAIZANMJ33WIPHTHDITVWHB6KV3IQIAJ4QFPAUQVBSLR5HRJBONYYEMY` for `lattice`, `CDG26N43SMKE4ZOJMNOTHHI3SOSUYLINTXTLJAD2GVFDESYUXOHJWTBO` for `hash`. Fable's review of `pq` found this.

If a maker's rent runs out it is archived like anything else, and `renew` brings it back unchanged. Wallets that exist do not need it.

## Keys

One file, as before. The secrets for all three signatures are made from the same 32 bytes:

| | |
|---|---|
| Ed25519 | as every Stellar account does it |
| ML-DSA-65 | seed = HMAC-SHA-256(secret, "bare ML-DSA-65") |
| SLH-DSA | the two secret parts = HMAC-SHA-256(secret, "bare SLH-DSA-SHA2-128s"), the public seed = the first half of HMAC-SHA-256(secret, "bare SLH-DSA-SHA2-128s public") |

Breaking Ed25519 gives an attacker a number that was made from those bytes with SHA-512. It does not give them the bytes, so the other two stay secret.

What is signed is what Stellar gives every contract to check: a hash of the network, a number that works once, the last ledger, the wallet's own address, and the exact call with all its arguments. The wallet's address is in it because these permissions are of the newer kind, `ADDRESS_V2`. So a signature works once, for one call, for one wallet, on one network.

**Do not sign the older kind of permission with these keys.** It leaves the wallet's address out, so if one key has two wallets, what is signed for one could be used at the other. `pq` and `lattice` have the same ML-DSA key. `bare` only signs the newer kind.

Signatures are of the standard kind with an empty context, so any other program can make them too. OpenSSL's are accepted. In a `hash` signature the public key goes after the first 16 bytes, because the contract hashes them in that order.

## Using them

```
build/bare address keys/me hash                        # where it is, or will be
build/bare pay    keys/me C... 50000000                # put money in
build/bare wallet keys/me hash                         # create it. Another account can do this for you: hash:keys/me
build/bare pay    keys/me G... 1000000 hash            # pay from it
build/bare pay    keys/other G... 1000000 hash:keys/me # the same, but another account sends it and pays the fee
build/bare renew  keys/me 30 hash
build/bare invoke keys/me C... WASM-HASH deposit +xlm ... sign:hash
```

- **Wallets that exist cannot change.** Pay what is in them to a new one.
- **Any account can send for you and pay the fee.** Several can at the same moment. So the day your own account is emptied, somebody else's will do.
- **The other side of that: anybody who sees what you signed can send it too**, for up to 40 seconds. It counts once, and does only what you signed. But if theirs is first, the payment is made and your own transaction fails. So `bare` waits until the permission has expired and tells you if somebody else used it. If you stopped it before that, or it lost sight of the network, look at the wallet before you pay again.
- **Do not wait for the day.** On that day everybody moves at once, and fees are paid from accounts that are being emptied.
- **Prices can change.** Validators vote on what instructions cost. If checking a signature gets more than 6% dearer, payments from these wallets fail until the numbers in `legacy/src/pq.c` are raised. That is a change to `bare`, not to the wallet. A failed payment costs its fee and moves nothing.
- **A wallet that somebody else signs for can agree to one level at a time.** The contract part is tested: a `small` wallet and a pool that belong to a `hash` wallet. `bare` cannot yet sign for such a chain.

## What only Stellar can do

Stellar's plan is in stages. Checking ML-DSA inside contracts is done and is what `lattice` uses. Keys of this kind on ordinary accounts, and so for fees, are planned for the first quarter of 2027, and being ready to retire Ed25519 for the second. There was no published proposal for either when this was written, and no date for validators' votes or for the connections between them. When accounts can have such keys, `tx_sign` in `src/tx.c` and `ed25519_verify` in `src/consensus.c` are the places to change.

## What was tried

**Sizes.** `lattice` was 252 bytes when it hashed each key by itself, and 246 with a tighter way through its arguments. One hash over both keys made it 230. Two more tricks were left out. Adding the result of a comparison to the key saves 2 bytes, but it is only safe because of how the host numbers its types. Using the Ed25519 key as the signature's context saves 4, but then other programs' signatures would no longer do.

`hash` was 1,139 bytes. OpenAI's Astra rewrote it in 1,025, which is also an eighth faster, by letting everything overlap in memory. The same rewrite can be had in other sizes:

| | Bytes | Million instructions | |
|---|---|---|---|
| fastest | 1,293 | 30.4 | Saves 185 stroops a payment and costs more rent. Not kept |
| [`hash`](../legacy/lang/wire/hash.wire) | 1,025 | 31.0 | What `bare` uses |
| [`hash-small`](../legacy/lang/wire/variants/hash-small.wire) | **983** | 32.9 | The smallest contract we know that a quantum computer cannot open |
| [`lattice-only`](../legacy/lang/wire/legacy/lattice-only.wire), legacy | **193** | 4 | ML-DSA-65 without Ed25519: the smallest if you trust it alone |

**Tests.** What runs is what is compiled from the source, by both compilers, and `bare` carries the same bytes.

| | |
|---|---|
| Both signatures in C (`tests/mldsatest.c`, `tests/mldsa.py`) | NIST's and Wycheproof's vectors, 10,000 more keys and signatures against a published hash, and OpenSSL in both directions |
| The contracts in Stellar's own host (`legacy/tests/pqwallets.py`) | 2,000 damaged signatures for each, another key, used signatures, signatures for something else, and OpenSSL's as well as ours. For `pq` also 17 other ways to put the map together, a signature with a context, and the first instance used as a wallet |
| Every byte of `pq`, `hash` and `maker`, one more and one less | 2,662 changes. The tests notice every one to `pq`, and all but 62 to the others, and each of those was looked at: it changes nothing, or something that cannot matter |
| With other contracts (`legacy/tests/examples.py`) | Deposits, swaps, tokens and batches from both, and both as the owners of other wallets and of a pool |
| Paying twice (`pq/seqtest.c`, `pq/liars.c`) | 300,000 games against somebody who holds every permission, and the client itself against somebody who sends ours before, with, or after us |
| Real consensus (`legacy/tests/archival.py`) | The whole client against Stellar Core: created, archived, brought back, paid from, and two accounts sending for one wallet at once, two payments and the same one |
| Reviews | Four by Claude Fable, who had written none of it. The last was of `pq` alone: "Nothing found that lets anyone but the key holder make a real wallet agree to anything". **Not reviewed by anybody else:** four corrections to `bare` made during or after the third review. It recognizes its own earlier try, says something else after losing the network, does not take a ledger it cannot read for the end of a window, and puts the owner's secret in a permission's number. They only have tests |

**What went wrong on the way**, because it can go wrong for anybody who builds such a wallet:

1. *The address did not stand for the code.* The first review found it, and that is why there is a maker.
2. *Two accounts could not pay from one wallet at the same time.* The live network found it. Each took the permission's number from its own sequence number, and both had the same one. The second payment was refused.
3. *A payment could be made twice.* The second review found it. When a transaction had to be built again, the wallet signed a second permission while the first was still good, and anybody could have sent that one too. Nobody did. Now a request has one number per window, a permission ends before the next window begins, and `bare` watches for it.
4. *`bare` gave bad advice.* The third review looked only at that repair and could not make one command pay twice. But when `bare` lost the network, it said to repeat the command within 30 seconds, when most of that time was gone. Now it says until when the payment can still be included, and to look first.
5. *`bare` took its own first try for somebody else's.* The live network found it, when a payment was interrupted and repeated before it was included. Nothing was paid twice, but the message was wrong.

The number also has the owner's secret in it. Without that, anybody could work out the number of a payment they expect, send junk with it, and `bare` would refuse to pay. Somebody who sees a permission can still do that to this one, or simply send it.

About the contracts the second review said: "I found nothing wrong in `hash.wire`, `maker.wire` or `lattice.wire`, and I would not change a byte of them." It compared all of `hash` with FIPS 205, instruction by instruction, and changed one bit in each of the 7,888 bytes of a signature. All were refused.

## Live on testnet

With XLM, unless it says otherwise. First [`pq`](https://stellar.expert/explorer/testnet/contract/CDRD6VO7K76OHMOABYHGGRH46H5KHPLTJYNASVKJTCWT5SPJG6OGSRNK):

| | Ledger | Fee in stroops |
|---|---|---|
| Its code, then the first instance, which creates the others | [6409698](https://stellar.expert/explorer/testnet/tx/d9641bdb472679a20196b761f4835bbede53078829d0e5d9fb8c8ebb6cef522c), [6409700](https://stellar.expert/explorer/testnet/tx/1bf0ecfcdb1edfb0f7fb1428be669348763476fa3f3551d1a53a2480750000d6) | 969,257, once for everybody, and 15,976 |
| Money arrives before the wallet exists | [6409702](https://stellar.expert/explorer/testnet/tx/a4052b2a651e43cb451c9d4df875b2bfc33721c3a4091c7ae92fd92eeff57e0f) | 101,227, mostly rent for the first balance |
| Another account creates it | [6409704](https://stellar.expert/explorer/testnet/tx/bc1fac9357d96a892edfd7e8cbcf5b841cf04bd58564c92e62f3f435a4398147) | 14,850 |
| It pays | [6409706](https://stellar.expert/explorer/testnet/tx/f374b3f682ff2f03f923f98f460718ac16c6a41670ae335f662ce4e84f787b1b) | 22,185 |
| Another account sends a payment for it | [6409714](https://stellar.expert/explorer/testnet/tx/d5ee51621a2b2e3867b7d30f94bf11f2047ba676b6a2c0ebd7a571784592767c) | 22,185 |
| A stranger tries to take from it | [6409720](https://stellar.expert/explorer/testnet/tx/bfbdcb62108a4cc1ff7640d239200e8f9a968a41be0845a6fce8161a089fd740) | refused |

The others are [`hash`](https://stellar.expert/explorer/testnet/contract/CBYSZZKGBJV3RXR5OZFXNFXKXVWX4MCQDYMM6PHCJD45KXB6XLUV2HYY) and [`lattice`](https://stellar.expert/explorer/testnet/contract/CDW3OGA32EJJH6MVX3PGEKIB3PKW2C2DSZIKWD3W2NEUFRHDNYLFDQRI). `bare result` has proven each outcome from the archive.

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

Everything here is paid for until June 2027: 180 days cost 4.6 XLM for `hash` and 2.6 for `lattice`, nearly all of it for code that every wallet of that kind shares.

## Sources

[CAP-87, ML-DSA in contracts](https://github.com/stellar/stellar-protocol/blob/master/core/cap-0087.md) · [Stellar's quantum plan](https://stellar.org/quantum-readiness) and [its latest update](https://stellar.org/blog/foundation-news/stellars-quantum-preparedness-update) · [Stellar on choosing an ML-DSA setup](https://developers.stellar.org/docs/build/quantum-readiness/choosing-a-setup) · [FIPS 204](https://csrc.nist.gov/pubs/fips/204/final) and [FIPS 205](https://csrc.nist.gov/pubs/fips/205/final) · [NIST](https://www.nist.gov/pqc/nist-statement-implications-recent-research-cryptographic-security), [NCSC](https://www.ncsc.gov.uk/news/ncsc-statement-on-recent-post-quantum-cryptography-research) and [Trail of Bits](https://blog.trailofbits.com/2026/12/01/answering-your-questions-about-anthropics-lattice-cryptography-results/) on the new attack · [ANSSI on using two kinds together](https://cyber.gouv.fr/en/publications/anssi-views-post-quantum-cryptography-transition)
