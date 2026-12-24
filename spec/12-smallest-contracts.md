# The smallest contracts that pay XLM

**Legacy, since 2026-12-23.** The wallets on this page obey an ordinary account, whose Ed25519 key a quantum computer could break. Their source is in [`legacy/lang/wire/legacy`](../legacy/lang/wire/legacy). For new wallets take `pq`, in [spec/14](14-quantum.md). `bare` does not know these any more. Version `8cac4b0` was the last that did, and what this page says about `bare` is about that one. What is said here about size and safety still holds.

Checked in the protocol 30 host (`legacy/tests/wire.py`) and live on testnet, 2026-12-23. Sources: `legacy/lang/wire/`.

## Result

| | Wasm | What it is | What to know |
|---|---|---|---|
| `once` | **78** | Creating it is the payment. No code of its own. | One payment. XLM left behind is lost. |
| `purse` | 122 | Lets its creator spend, through an allowance. Stores nothing. | Strangers can cancel the allowance or send the XLM to its creator. They cannot take it. |
| `small` | **109** | Pays when its owner agrees. Stores the owner. | Needs `setup`, 112 bytes, for the one moment of its creation. |
| `account` | 131 | `small` and its setup in one. | The smallest wallet that needs no other contract and has no gap. Tried in the host only. |
| `owned` | 131 | Pays when its owner agrees. Stores the owner. | A detached signature does not cover the function name. Harmless for XLM, see below. |
| `wallet` | 134 | Pays when its creator agrees. Stores nothing. | Least on the ledger in total. |

For comparison, the same wallet written with Stellar's Rust SDK (`legacy/tests/compare/rust-wallet`, optimized) is 983 bytes. Part of that is an interface description, which ours do not carry.

A contract also has an entry of its own on the ledger, and the code is stored once however many contracts use it. So the least code is not the least storage:

| | Code, shared by all | Each contract's own entry |
|---|---|---|
| `small` | 109, and 112 for `setup` | 156 |
| `account` | 131 | 156 |
| `owned` | 131 | 192 |
| `wallet` | 134 | **104** |

## How a contract pays

XLM lives in a built-in contract. A contract pays by calling its `transfer(from, to, amount)`. The asset contract asks `from` to agree, and a contract that makes the call itself has agreed. So every one of these comes down to one host function, `call(contract, function, arguments)`, and the question of who may trigger it.

## Why 78

| Part | Bytes | |
|---|---|---|
| Header | 8 | fixed |
| Type of `call` | 10 | must match the host's exactly |
| Import of `call` | 9 | |
| Export as `__constructor` | 19 | |
| `contractenvmetav0` | 32 | the protocol version. Leaving out or shortening any part of it is refused |

There is no function and no code: the module imports `call` and exports it again under another name. A constructor runs once, when the contract is created, and only its creator can create it. The arguments of the payment are the constructor's arguments. The XLM is sent to the contract's address first, which works before the contract exists.

Exporting `call` under an empty name instead gives 65 bytes and a contract that anyone can empty.

No smaller one was found, by us or by a second model asked to beat it. The argument that none exists: only `call` and `try_call` can move a contract's XLM, both need this type and this import, and only two names are protected from strangers, `__constructor` and `__check_auth`. The second is longer in total, because no host function fits it. This is an argument from the list of 202 host functions, not a machine-checked proof.

### 78 bytes, many payments, with a deadline

The one call can also be `approve(self, creator, amount, last ledger)`. Then the creator pays from the contract with `transfer_from` as often as they like, without running any code of the contract. An allowance lasts at most 3,110,400 ledgers, about 180 days. After that, whatever is left is lost.

## Why the address can be the owner

A contract's address is SHA-256 of the network, the creator and a salt, and `get_contract_id(creator, salt)` computes it. So a contract does not have to store who made it:

```
pub "" owner salt token fn rest = auth owner; call token fn (front rest (id owner salt))
```

The caller says who the creator is. The host checks that this person agreed. The payment is "from" the address that this person's contract has. Name someone else, and that is another address, for which this contract cannot speak, so the asset contract refuses.

This saves a constructor, a storage write and a storage read, and 88 bytes of rent for as long as the contract lives. It costs 156 bytes more in every payment's transaction. On testnet: 18,891 stroops less to create, 295 more per payment.

It also means the wallet's address follows from the key. `bare pay KEYFILE TO STROOPS wallet` needs no contract address.

## Why 109

A contract does not need a function for paying. When XLM's `transfer` is asked to take money from a contract that is not the caller, the host asks that contract, by calling its `__check_auth` with the list of calls in question. This answers "if my owner agrees to exactly this list":

```
pub __check_auth hash given what = auth (get 2 2) what
```

| Part | Bytes | |
|---|---|---|
| Header and `contractenvmetav0` | 40 | fixed |
| Types of `get` and `auth`, and of the function | 16 | |
| Imports of `get` and `auth` | 15 | |
| The function and its export as `__check_auth` | 22 | |
| Code | 16 | 10 of them are instructions |

Storing the owner takes 22 bytes more: another import and another export. That is `account`. But the code that stores the owner runs once, so it does not have to stay. `setup` is a contract whose constructor stores the owner and then replaces its own code with `small`. Both happen inside the creation, which only the creator can authorize and which fails as a whole. Afterwards there is no constructor left, and the host lets nobody call one anyway.

The owner's permission names the token, the function and all its arguments. It does not cover the number and the expiry in the wallet's own permission, which anyone may choose. It does not need to: the owner's permission can only be used once.

Five models were asked to beat 134 bytes. Four found `account`, each on its own, and none found a smaller one without a second contract or a deadline. One named 109 as possible, but with an installer that strangers could hijack. The fifth was stopped by its provider's filter. By counting, a wallet must read who owns it and ask them, and the shortest way to do both in a function the host will call is these 109 bytes. That is an argument, not a proof.

## What was tried against them

110 calls in `legacy/tests/wire.py`, among them: a stranger paying themselves, naming the real owner, naming themselves, repeating the owner's call, taking the XLM directly, running the constructor again, approving themselves, calling the contract back from inside, another salt, another token, negative amounts, other functions of the asset contract. Three of them live: ledger 6404904 (`owned`), 6404969 (`wallet`) and 6406051 (`small`), all refused.

**Permissions signed separately.** An owner can sign a permission and let someone else send it. With `small`, `account` and `wallet`, that person can use it once, unchanged. Another receiver, amount, function or token is refused, and so is a second use. This was run in the host with real signatures. `bare` cannot make such permissions yet: it always sends as the owner.

**`owned` and detached signatures.** The owner agrees to the arguments of the transfer, not to the function's name. In a transaction the owner sends themselves, as `bare` does, the whole transaction is signed and this does not matter. If the owner signs separately and someone else sends it, that person could put another function's name in. The asset contract has one other function with these arguments, `burn_from`, and it refuses XLM. For other tokens, use `wallet`.

**`purse`.** Anyone can call it. All it can say is "from me, to my creator". A stranger can therefore set the allowance to zero or move the XLM to the creator's account. And if the creator ever approves the purse itself as a spender of their own XLM, a stranger can use that. Never do that.

**What none of them protect against:** a stolen key. A contract whose rent runs out is archived, not lost, and `bare renew` brings it back. Using it does not extend its rent.

## Live on testnet

| | Contract | Fee in stroops |
|---|---|---|
| `once`, one payment | `CABM2ECUHI3GNOTKVE3MKOWANW3XJGZPX77SWXJBE2MFE2MS4ICGIO4V` | 32,020 to create and pay |
| `once`, allowance until ledger 9400000 | `CCV6VP6O7DEKO6KE6I3KZRSWN36LR4PMTTPXXR4CM2K6RXCWS57NHTFU` | 809,045 to create; 9,106 per payment to an account, 8,292 to a contract |
| `purse` | `CAE5P5OF4Q4L6MQAZPRBDQ7NTTS5T7N4B3WH5T36DGDC3Y7JTBI2L7J4` | 27,917; 9,106 and 8,292 |
| `owned` | `CBNCQVIECV5PTCW466WK43EDXUWWZDYT4LNFBKLX3ZSMQKWP7A54YQKJ` | 45,696; 6,963 and 6,149 |
| `wallet` | `CDX2EKIVWGAB75DV64VRFUNALXUHCM2LFASB6PKEPU5WKMBPOVXASYZK` | 26,805; 7,258 and 6,444 |
| `small` | `CBXYZQLRKMRVHMUHRQ4NI6JIFSN3LXSD2BSPAYGIGAVXBIWLH42SGCLK` | 39,673; 10,360 and 9,536 |

- `small` costs more per payment because the network has to remember the number in the wallet's permission until it expires.
- An allowance costs more per payment than running our code, because it is one more entry to write.
- The first XLM a contract receives costs about 211,000, the rent for its balance.
- Uploading costs about 1.4 to 1.75 million stroops (0.14 to 0.17 XLM). The network keeps one copy of each module, so that is paid once by whoever comes first.
- An ordinary payment between accounts costs 100. A contract is worth it for its rules, not its price.
