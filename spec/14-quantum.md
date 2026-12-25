# Quantum computers

A large enough quantum computer can work out an Ed25519 private key from the public one. Nobody is known to have one. An account's address *is* its public key, so on the day somebody does, every ordinary Stellar account is open to them, and so is every wallet that asks such an account for permission. This is what that means for each part of this project, what is done about it, and what only Stellar can do. 2026-12-24.

The wallet itself is in [`pq/`](../pq), and [spec/17](17-pq.md) describes it.

## In short

- **What is in the wallet does not depend on Ed25519.** It wants an ML-DSA-65 signature and nothing else. If ML-DSA is broken, it is open.
- **Whatever obeys an ordinary account is as unsafe as that account.** The wallet as the owner is safe, and it can own anything an account can.
- **The network itself is not safe yet.** Fees are still paid from an ordinary account, and validators still sign with Ed25519. Only Stellar can change that.

## What relies on Ed25519, and what happens when it falls

| | Then | Who can fix it |
|---|---|---|
| Money in an ordinary account | is gone | Stellar. Until then, move it to a wallet |
| Tokens | What a wallet has of one is as safe as the wallet, and so is a token that a wallet made. But whoever breaks the key of an asset's issuer, or of the admin of the token in `token/`, can make more. An issuer can also freeze an asset or take it back, if the asset allows that | For assets, Stellar |
| The account that sends a transaction and pays its fee | can be emptied. That costs you the fees in it. The wallet does not need that account | Stellar. Any other account can send for you |
| Validators' votes, in `consensus.c` | Somebody could show you a false history. They still cannot make a wallet agree to anything else, but they could tell `pq` that a payment did nothing, and then it signs the same one again, up to 5 times in all | Stellar |
| The connection to a validator, in `overlay.c`. It also rests on X25519, which falls with it | Somebody in between could change or withhold messages, as an internet provider can already withhold them. It is not encrypted, so there is no secret in it to collect today and read later | Stellar |
| Addresses, ledger hashes, archives | SHA-256. A quantum computer makes it weaker, not weak | Nothing to fix |

**Do not wait for the day.** On that day everybody moves at once, and fees are paid from accounts that are being emptied.

## What only Stellar can do

[Stellar's plan](https://stellar.org/quantum-readiness) has three stages:

1. **Contracts can check ML-DSA.** On mainnet since November 2026, with protocol 30. The wallet uses it.
2. **Ordinary accounts can add an ML-DSA key** and keep their address. Planned for the first quarter of 2027. An account will be able to ask for ML-DSA and Ed25519 together. This is also what fees need.
3. **Ed25519 can be retired.** To be ready in the second quarter of 2027, and to be done only if it is needed.

There is no date for validators' votes or for the connections between them. Among what was published by 2026-12-24:

- [CAP-91](https://github.com/stellar/stellar-protocol/blob/master/core/cap-0091.md), a draft of 14 December, prepares for stage 2. With it a signature on a transaction names its whole key, where today it has only 4 bytes to recognize it by. It adds no ML-DSA keys yet.
- Discussions about [how to write such a key as text](https://github.com/orgs/stellar/discussions/2083) and about [validators](https://github.com/orgs/stellar/discussions/2084).
- A discussion about [one standard context](https://github.com/orgs/stellar/discussions/2091) for ML-DSA signatures that contracts check. The wallet stores the context for each key, so its code could take another one. Its client only uses an empty one.

When accounts can have such keys, `tx_sign` in `src/tx.c` is the place to change. For validators it is where `src/consensus.c` and `src/overlay.c` call `ed25519_verify`, and `x25519` in `src/overlay.c`.

## Is ML-DSA alone enough?

Stellar has it built in, and its own developers recommend level 65 or higher. But in November 2026 a new quantum attack on structured lattices was published. It is not practical against ML-DSA, and NIST, the NCSC and others say to keep using it. It is a reminder that this kind of mathematics is young.

If it falls, the way out is a signature that rests on nothing but SHA-256, which every address and every ledger on Stellar relies on already: SLH-DSA (FIPS 205). Stellar has no built-in check for it, so a contract has to do that itself, with about 2,100 hashes for each signature. A wallet like that takes about a kilobyte of code, five times as much, and a payment costs about two thirds more. Asking for Ed25519 as well would not help against a quantum computer that breaks both.

## Who creates the wallet

An address says who created the contract, but not what code it has. If your account created your wallet, then whoever breaks that account's key could be faster and put their own code at the address, and wait for the money. So no account does it. Another contract does, [`maker.wat`](../pq/maker.wat), which creates any contract at an address that stands for its code and for what its constructor gets. It belongs to nobody, stores nothing and cannot be changed. Three things follow:

- **A wallet's address now stands for its code as well as its key.** Nobody can put anything else there.
- **Money can arrive before the wallet exists.** The address can be worked out without a network. Anybody may create the wallet later, for you or for themselves, and it comes out the same.
- **New code means a new address.** A later version of a wallet is a different wallet.

All of this is true once the maker is there. An account has to create it, and until then that account could put something else at its address. On testnet it is there, and the account has no power over it any more. After testnet is reset, on another network, or for a new version of a wallet, the maker comes first, and only then is it safe to send money ahead.

**Look at the maker itself, not only at what it does.** Since protocol 28 a contract's code can be a reference that somebody can change later. The account could create a maker like that, at the right address, with the right code today and other code tomorrow. So its instance has to say that it is ordinary wasm with the hash of the maker's code. Then it is for good, because no maker can change itself. `pq/testnet.py` looks at that.

If its rent runs out it is archived like anything else, and can be brought back unchanged. Wallets that exist do not need it.

## Keys

Both secrets are made from the same 32 bytes, the secret in the key file:

| | |
|---|---|
| Ed25519, for the account that pays the fees | as every Stellar account does it |
| ML-DSA-65, for the wallet | seed = HMAC-SHA-256(secret, "bare ML-DSA-65") |

Breaking Ed25519 gives an attacker a number that was made from those bytes with SHA-512. It does not give them the bytes, so the other one stays secret.

What is signed is what Stellar gives every contract to check: a hash of the network, a number that works once, the last ledger, the wallet's own address, and the exact call with all its arguments. The wallet's address is in it because these permissions are of the newer kind, `ADDRESS_V2`. So a signature works once, for one call, for one wallet, on one network.

**Do not sign the older kind of permission with these keys.** It leaves the wallet's address out, so if one key has two wallets, what is signed for one could be used at the other. The client only signs the newer kind.

Signatures are of the standard kind with an empty context, so any other program can make them too. OpenSSL's are accepted.

## What a client of such a wallet has to see to

- **Anybody who sees what you signed can send it too**, until it expires. It counts once, and does only what you signed. But if theirs is first, the payment is made and your own transaction fails. So a client has to wait until the permission has expired, and say so if somebody else used it. Whoever stops it before that has to look at the wallet before paying again.
- **A payment must not get a second permission while the first is still good.** When a transaction has to be built again, it needs the same number in its permission. So a request has one number for each window of 8 ledgers, and a permission ends before the next window begins.
- **That number must not come from the sequence number of the account that sends.** Two accounts that pay from one wallet at the same moment can have the same one, and the network takes a number once, so the second payment is refused.
- **The owner's secret has to be in the number.** Without it, anybody could work out the number of a payment they expect, send junk with it, and the client would refuse to pay. Somebody who sees a permission can still do that to this one, or simply send it.
- **A client has to recognize its own earlier try.** If a payment was interrupted and is repeated, the first one may still be included, and that is not somebody else.
- **After losing the network it has to say until when the payment can still be included**, and that one should look first. "Try again" is bad advice as long as the first try is open.
- **Prices can change.** Validators vote on what instructions cost, and a transaction says beforehand how many it needs. With too few it fails, moves nothing and still costs its fee. No validator tells a client the price, and the measurements in the public ledger files are not covered by what validators sign. But that a call failed for this reason is. So `ASK_WORK` in `pq/pq.c` is only a first guess, twice what it takes today, which costs 945 stroops more a payment. If a payment is proven to have failed because of it, `deliver()` waits until the permission has expired and sends it again with twice as much, up to three times.

`src/client.c`, `src/run.c` and `pq/pq.c` do all of this.

## Sources

[CAP-87, ML-DSA in contracts](https://github.com/stellar/stellar-protocol/blob/master/core/cap-0087.md) · [CAP-91, signatures that name their key](https://github.com/stellar/stellar-protocol/blob/master/core/cap-0091.md), a draft · [Stellar's quantum plan](https://stellar.org/quantum-readiness) and [its latest update](https://stellar.org/blog/foundation-news/stellars-quantum-preparedness-update) · [Stellar on choosing an ML-DSA setup](https://developers.stellar.org/docs/build/quantum-readiness/choosing-a-setup) · [FIPS 204](https://csrc.nist.gov/pubs/fips/204/final) and [FIPS 205](https://csrc.nist.gov/pubs/fips/205/final) · [NIST](https://www.nist.gov/pqc/nist-statement-implications-recent-research-cryptographic-security), [NCSC](https://www.ncsc.gov.uk/news/ncsc-statement-on-recent-post-quantum-cryptography-research) and [Trail of Bits](https://blog.trailofbits.com/2026/12/01/answering-your-questions-about-anthropics-lattice-cryptography-results/) on the new attack · [ANSSI on using two kinds together](https://cyber.gouv.fr/en/publications/anssi-views-post-quantum-cryptography-transition)
