# Contracts that call each other

**Legacy, since 2026-12-24.** These contracts, and the client `bare` that called them, are only kept as source in [`legacy/`](../legacy/). What is used today is in [spec/17](17-pq.md).

Deposits, swaps and several calls at once, with every wallet and with other contracts. Sources: `legacy/lang/wire/examples/`. Checked in the protocol 30 host (`legacy/tests/examples.py`), on real stellar-core on a private network (`legacy/tests/archival.py`), and live on testnet, 2026-12-23.

## The contracts

| | Wasm | First version | Billed for rent | What it does |
|---|---|---|---|---|
| `coin` | **209** | 228 | 27,167 | A token with a fixed supply |
| `vault` | **279** | 331 | 31,960 | People put one token in, and take out what they put in |
| `pool` | **336** | 395 | 34,690 | Swaps between two tokens, at a price that follows from what it holds |
| `batch` | **138** | 185 | 24,087 | Several calls in one transaction. All happen or none |

The network bills a contract's code for the memory it takes once it is loaded, not for its bytes. So 24,000 to 35,000 bytes are paid for whatever the size of these files, and a byte of code saved counts little. What a call reads and writes counts more, and none of these stores anything it could work out.

`vault` is created by `setup`, like the small wallet, and has no constructor. The same would make `coin` 193 and `pool` 289 bytes. That would save 1% and 6% of their rent, and each would need another contract to create it. So they keep theirs, and the others are in `legacy/lang/wire/variants/`.

## Who can use what

| | Pay | Deposit, swap | Be used by another contract |
|---|---|---|---|
| An account | yes | yes | yes, if it agrees |
| `small`, `hash`, `lattice` | yes | yes | yes, if its owner agrees |
| `wallet` | yes | **no** | yes, if its owner agrees, to pay |
| Another contract, with its own money | yes | if it says so beforehand | |
| Another contract, with a `wallet` it owns | yes | **no** | |

There are three ways for a contract to agree to a payment, and they explain the table:

1. **It makes the call itself.** That is all `wallet` does. In a deposit, the vault calls the token, and the token asks the wallet, which has no way to answer.
2. **It is asked.** The host calls its `__check_auth` with the list of calls in question. That is `small`, `hash` and `lattice`, and the pool for its owner.
3. **It says so beforehand**, with `authorize_as_curr_contract`, for one exact call that the contract it calls next will make.

## What to know before using them

- **Fund the pool with both tokens in one `batch`, and empty it the same way.** While one side is empty, the other is free for anybody. Refusing swaps in that state would not help: a thief would first send a single unit.
- **The pool's owner has to be an account, or a wallet of any kind but `wallet`.** With a `wallet` as the owner, nobody can take the money out. It needs two different tokens.
- **Nobody agrees to a `batch`, only to the calls in it.** Someone who sends the transaction for you can leave calls out. If you send it yourself, that cannot happen.
- **Never send money to `batch`.** Anybody can make it pay that out. Tokens sent to the vault without `deposit` stay there for good.
- **The pool's fee is rounded down**, so 255 units are free of it. With XLM that is worth less than the transaction.
- **Amounts stay below 2^55**, which is 3.6 billion XLM. Larger ones are refused. If the pool holds more, it stops until its owner takes some out, and a stranger can cause that by giving it that much.
- **`coin` does not check that the receiver is an address**, and it sends no events, so explorers do not show its transfers.
- **The vault and the pool trust their token** to be an honest one that refuses negative amounts. Its creator chooses it.

## What was tried

`legacy/tests/examples.py`, in a few seconds:

- Random calls by the owner and by strangers, through `wallet` and `small`, with absurd amounts and wrong types. After every call every balance has to be what a few lines of Python say, and whoever paid has to have been asked for that exact call with all its arguments. 6,000 worlds, 276,000 calls.
- The table above, in 89 calls, with a contract that owns money and a wallet of its own, and with a swap that one person signed and another sent: it works once, and with other numbers not at all.
- The variants in `legacy/lang/wire/variants/`, in the same way.
- 21 versions broken on purpose. All are noticed.

`legacy/tests/archival.py` does the same deposits, swaps and batches through `bare` and real consensus, with a thief who is refused. `legacy/tests/wire.py` compiles all four with both compilers, which agree on every byte.

Five models reviewed the first versions. Four wrote smaller ones, and most of what is here is from the smallest set. They found that the first vault failed when asked about a stranger's balance, that the test never looked at `balance`, and that it granted whatever was asked, so it could not see a contract that asks for too little. All three are fixed.

## Live on testnet

`coin` [`CAX546JQ7ZQZUWB2POL3WXK2GPA7RS56PCWO3DRIGA4QEZ7JHDJ62OXZ`](https://stellar.expert/explorer/testnet/contract/CAX546JQ7ZQZUWB2POL3WXK2GPA7RS56PCWO3DRIGA4QEZ7JHDJ62OXZ), `vault` [`CAIBBGAITCSBNE5NYKIQQPXGT3XZVAOESPLLXFZQAW4JMSIA6KZN5Q2M`](https://stellar.expert/explorer/testnet/contract/CAIBBGAITCSBNE5NYKIQQPXGT3XZVAOESPLLXFZQAW4JMSIA6KZN5Q2M), `pool` [`CDWRTXCGD6SBGRI4PC7UIUP2Q7P7RR444XUGRRZ3MD44EQ4PQMSG5YAG`](https://stellar.expert/explorer/testnet/contract/CDWRTXCGD6SBGRI4PC7UIUP2Q7P7RR444XUGRRZ3MD44EQ4PQMSG5YAG), `batch` [`CDJFK4VTGKF5VYMHRPFV75AFQZJOZGL3SSSORN2YLMXM2HPW3KNVVVBC`](https://stellar.expert/explorer/testnet/contract/CDJFK4VTGKF5VYMHRPFV75AFQZJOZGL3SSSORN2YLMXM2HPW3KNVVVBC)

| | Ledger | Fee in stroops |
|---|---|---|
| Both sides of the pool funded in one batch | [6407374](https://stellar.expert/explorer/testnet/tx/662e8d43c3e76ee5fa230cea88404cea67b269e24ec940edd6967e74cf2c9fb6) | 119,158, mostly rent for new balances |
| The small wallet deposits 1 XLM | [6407378](https://stellar.expert/explorer/testnet/tx/a0199e43dc3def870bc3192c4a32b9fd5a56b3213519b5fbd65ebe73e39d4b27) | 120,089, the same |
| and takes out 0.4 | [6407380](https://stellar.expert/explorer/testnet/tx/c0aa307fd4b82efbac7b92f282be3a97833e0991fd9a8c05310fa8cb52dbc2b0) | 12,037 |
| It swaps 1 XLM for 4.5 coins | [6407382](https://stellar.expert/explorer/testnet/tx/dd0768053799180624703c506ad2f2ca7570adcc0efc37cbe468ecbb9c988d7b) | 27,544, with rent for its first coins |
| and 2 coins back | [6407384](https://stellar.expert/explorer/testnet/tx/50cd3f4756495cc1cf214febc6a313dc1a6e86fb0c354a59b12332a0df354ebf) | 14,996 |
| Another contract makes the wallet pay two at once | [6407436](https://stellar.expert/explorer/testnet/tx/0e8c9bcb7a5e5969b55b90f8c196c6b19bbc9bc54565c5a0fbbea1995816b4ee) | 11,244 |
| A stranger tries that with the same wallet | [6407436](https://stellar.expert/explorer/testnet/tx/d2d3eec09ec2c8ad4841ea3818551a5f8c486bcbd11cb5bff2742d04b88e4739) | refused |
| A stranger tries to take out the deposit | [6407392](https://stellar.expert/explorer/testnet/tx/202a82143930fd13a31d3ae07b2e60bc61567cea288a08f5fdc94f84aa470de5) | refused |
| A swap that takes too much | [6407394](https://stellar.expert/explorer/testnet/tx/9a593b40bf2a7cf328b7ce1ac0d90430ee97220fa4641b9b8eecd220911c2e35) | refused |

Uploading the four cost 0.38 XLM together, once for everybody.

## Rent

Extending costs the same whoever does it, and most of it is for the code, which all contracts with the same code share. For 30 more days on testnet:

| | Fee in stroops |
|---|---|
| `small`, with its code | [2,364,849](https://stellar.expert/explorer/testnet/tx/f72ca85e3e7ae0d03d4d2a2620630d2311dfb0384963fdd6672570f7c6d165a3) |
| `wallet`, when its code was already paid for | [42,779](https://stellar.expert/explorer/testnet/tx/db650e8540c56188437e410673c5db061f34d73de6342a557218e2e11ab5e3ba) |
| The restore that comes first, when there is nothing to restore | 10,361 |

`bare renew` sends a restore and then an extension. Stellar skips entries that are missing or already paid for, so neither needs to know the state. It also means that **renewing a wallet that does not exist reports nothing**. It only pays for the code.
