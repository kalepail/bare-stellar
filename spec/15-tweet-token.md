# 15. A tweet-sized Soroban token

[`token/token.wat`](../token/token.wat) is a Stellar token that fits in one post on X. Stock `wat2wasm` makes 682 bytes of it, standard Brotli makes 382 of those, and Base2048 makes 278 characters, within X’s 280-character limit. No tool of our own is needed to get from the text back to the contract.

| | |
|---|---|
| Raw WASM | **682 bytes**, SHA-256 `17137c9e176ffe9412cf93b585a1b75865f7ebc7edd804709fc6bff0d6d7a19d` |
| Brotli, `-q 11 -w 16` | **382 bytes**. With `-w 22` it is also 382 |
| Base2048 | **278 characters**, all of weight 1 in `twitter-text` |
| Functions | the ten of SEP-41, `mint`, and `__constructor(admin)` |
| `transfer` goes to | plain, `M...` (CAP-67) and `W...` (CAP-84) addresses |
| `name` and `symbol` | the admin's address as text. `decimals` is 0 |
| Events | none, so it is not all of SEP-41 |
| Needs | protocol 30 |
| On the ledger | one entry for each balance and two or three for each approval: [how it stores things](../token/STORAGE.md) |

It is a size experiment, **not for real money**. This 682-byte build ran [on testnet](16-testnet.md#the-token-in-token) and passed the Protocol 30 native host and browser checks. It has not run on mainnet.

**The first approval is expensive.** `approve` gives the code and the instance the longest life there is, 180 days, and whoever calls it pays for that. On testnet the first one cost 40,964,715 stroops, about 4.1 XLM.

**Do not send it to an exchange's `M...` address.** The tokens arrive, but the number in that address, which says whose deposit it is, is only in the transaction's arguments and in no event, so the exchange may not see it.

It answers a challenge. In December 2023 Tomer Weller replied (`x.com/tomerweller/status/1738312351345254746`) to a post with a 66-byte contract in Base64 (`x.com/kalepail/status/1738301249349472546`):

> *"Your next challenge is demonstrate a tweet-sized token implementation that passes @NewbieBrian's token fuzzer. Godspeed :)"*

That fuzzer is [`brson/soroban-token-fuzzer`](https://github.com/brson/soroban-token-fuzzer). It tests the ten functions of SEP-41 and `mint`, all of `i128` with both ends, real agreement from accounts and contracts, approvals that end, days that pass, and `transfer_from` of zero. It is made for protocol 20, whose host refuses this token. [PR #16](https://github.com/brson/soroban-token-fuzzer/pull/16), open on 2026-12-24, brings it to protocol 30. What was run against this token is [`token/test.py`](../token/test.py).

## How it fits

- **13 host functions:** `m._`, `m.0`, `l._`, `l.0`, `l.1`, `l.8`, `a.0`, `a.2`, `a.4`, `i.6`, `i.7`, `i.8`, `x.3`.
- **One routine for adding and taking away.** `$delta` computes `((balance ^ mask) + n) ^ mask` on two 64-bit halves. The mask is 0 to add and -1 to take away.
- **An error is a storage type that does not exist.** The sign of the result and of the amount is folded into the type, `1 ^ (sign >> 63)`: 1 is persistent, -2 is nothing, and then the host refuses to store and undoes the whole call. So there is no branch and no `unreachable`.
- **Void is put to use.** Storing, agreeing and extending all return Void, which is 2. `ctz` makes the storage type 1 of it, and `eqz` the key `false`.
- **No function declares a local.** Helpers take a first parameter that they ignore, so what the call before returned has somewhere to go, and use it as scratch space.
- **`approve` checks itself.** It writes the end and the amount, takes the amount away again through the same path as a payment, and puts it back. That refuses a negative amount, something that is not an `i128`, and an amount above zero whose end is over.
- **An approval ends without an `if`.** The amount is under `{K: false}`, and what is read is `{K: is it over?}`. Once it is over that is `{K: true}`, which is always 0.
- **The constructor checks its admin.** `a.2` rejects a non-Address admin before the contract writes storage.
- **Receivers have to be addresses.** `a.2` (`address_to_strkey`) refuses everything else. Without it, a transfer to the map `{K: false}` would be an approval that nobody gave. The spender in `approve` and `from` in `burn_from` are checked in the same way.
- **Muxed receivers.** The tag of a plain address is 77 and of a muxed one 78, so the lowest bit says whether `a.4` has to unwrap it.
- **Equivalent shift counts and declaration order.** An i64 shift uses the low six bits of its count, so `-1` and `63` both shift by 63. The chosen order and encoding gave the smallest Brotli stream among those tried without changing behavior.

## Exact lower bounds

1. **Plain Base64 (210-byte cap in 280 chars) is mathematically impossible.**
   - Unavoidable static framing for the 11 exports (`allowance`, `approve`, `balance`, `transfer`, `transfer_from`, `burn`, `burn_from`, `decimals`, `name`, `symbol`, `mint`) at their 5 distinct host ABI arities (`0..4` `i64` params → `i64`): 8B header + 32B `contractenvmetav0` + 33B type section + 115B export section = **188 bytes** before any import, function, or instruction.
   - Minimizing over `d` defined bodies and `h` host imports covering all 5 arities (`5d + 6h + 6[d>0] + 3[h>0]`) gives an exact unconditional floor of **219 bytes** (`legacy/tweet-token/trap.wasm`, 292 Base64 chars), which traps on every call.
   - A direct-storage semantic lower bound is **355 bytes**.
2. **Delegating to a built-in Stellar Asset Contract (SAC) cannot pass.**
   `mock_auths_for_command` signs root invocations for the token contract with empty `sub_invocations`, so any child SAC calling `require_auth` on the user fails authorization.
3. **X weight-1 Unicode capacity.**
   Under `twitter-text` v3, code points in `U+0000..U+10FF` have weight 1 (280 chars max). Stock `Base2048` packs 11 bits per weight-1 char → **385 bytes** in 280 chars. The current token's 382 bytes leave room for three more.

## Other builds

Each is kept for what is peculiar about it. The first two are in [`token/`](../token), the others in [`legacy/tweet-token/`](../legacy/tweet-token). All but `trap` are whole tokens, and none is for real money.

| Build | WASM | Brotli, in Base2048 | `wirepack`, in Base2048 | Peculiar |
|---|---:|---:|---:|---|
| [`published.wat`](../token/published.wat), [posted on X](https://x.com/kalepail/status/2136113908167365118) | 676 B | 383 B, **279** | | Constructor, muxed receivers, no events. Everything is in one entry, which [anybody can fill](#oversized-storage-finding-december-2026) |
| [`shared.wat`](../token/shared.wat) | 686 B | 384 B, **280** | | The same, and it checks the spender and `from` |
| `fable-core.wasm` | **649 B** | 374 B, **272** | 243 B, 177 | The smallest. No events. The first to call the function without a name is the admin |
| `fable-full.wasm` | 780 B | 455 B, 331 | 281 B, **205** | The same with SEP-41's events |
| `compact.wasm` | 908 B | 575 B, 419 | 338 B, **246** | Events. Deletes balances of zero. Only its deployer can set the admin: `i(admin, salt)` compares its own address with the one that follows from both |
| `compact-keepzero.wasm` | 885 B | | 327 B, **238** | The same, but it keeps balances of zero |
| `p30.wasm` | 1,041 B | 659 B, 480 | 367 B, **267** | Constructor, muxed receivers, and events that name the muxed address |
| `trap.wasm` | 219 B | | | Not a token: every call fails. It shows the [lower bound](#exact-lower-bounds) |

- **`wirepack.py`** is a packer of our own for small Soroban modules, so its texts need our unpacker. The two `fable` ones are packed with `_` as the name of the function that sets the admin. `fable-full.wp.wasm`, 781 bytes, is that one, and `wirepack` stores the types in an order of its own, so it does not take `published.wat`. With a label in front, `compact.txt` is 270 characters, `compact-keepzero.txt` 262 and `p30.txt` 280.
- **`fable-core.br` needs `-w 16`.** With `-w 22` it is 375 bytes. The WASM has the SHA-256 `ed8cbfaa186123d3c0ffc36067a62392636aa2fa80ede4922323a83d6d99b709`, that of the posted one is `0e05a7b91fc3a41c5cae098298dc0b1407283ef283459ba149d89f2879e85b1b`.
- **Setting the admin of `fable-core` and `fable-full` is a separate transaction**, and somebody else can come first. `compact` and those with a constructor do not have that problem.

### How `fable-core.wasm` fits in 649 bytes

It does most of what is described above. What is different:

- **Everything is in the instance** (storage type 2). So one `l.8` in `$akey` keeps the code, the balances, the approvals and the admin alive, and nothing is ever written to temporary storage. The fuzzer looks for a mistake there (`check_for_zero_allowance_bug`).
- **13 host functions:** `l._`, `l.0`, `l.1`, `l.8`, `x.8`, `x.3`, `a.0`, `a.2`, `m._`, `m.0`, `i.6`, `i.7`, `i.8`. `fable-full.wasm` has `v._` and `v.6` in place of `m._` and `m.0`, and `x.1` for the events.
- **Errors:** `(sign >>> 63) | 2` is 2, the instance, or 3, which does not exist.
- **An approval that is over:** `$akey` calls `l.8(x.8(), x.8())`, which returns Void, and `select`s between the key `K` and Void, where there is never anything but 0.
- **Setting the admin takes 13 bytes.** The storage type is `read(false) ^ 9`. While there is no admin that is `11 ^ 9 = 2`, and afterwards nothing valid.
- **It says it needs protocol 0** (`contractenvmetav0` with 12 zeros), which the hosts of protocol 20 and 30 both accept.
- **`opt.py` searches for the best order** of types, imports, functions and exports by simulated annealing. That takes Brotli from 399 bytes to 374.

The posted one says it needs protocol 30, in plain WAT with `(@custom "contractenvmetav0" ...)`, so stock `wat2wasm` makes exactly its bytes. `a.4` needs protocol 23 and constructors 22. Two things there only help Brotli: the end of an approval is checked by `$bump($exp, $max)`, which refuses anything but a `u32` that is not beyond the last ledger an entry can live to, and `$delta` uses `i64.shr_s`, which is there anyway, and not `i64.shr_u`.

## Oversized storage finding (December 2026)

**Anybody can fill the one entry in which the posted token keeps everything, and then it takes no new holders.** This is about [`token/published.wat`](../token/published.wat). `fable-core.wasm` and `fable-full.wasm` have the same hole. The current token does not.

`approve` takes any value as the spender, also `Bytes`, and stores it three times in the contract's instance: as the key of the amount, as the key of the end, and in the map inside that key. `burn_from` takes any value as `from` in the same way, and `transfer_from` uses the same code. Nobody has to agree but the caller, and the amount can be zero. The network allows [65,536 bytes for one entry](https://developers.stellar.org/docs/build/guides/fees/resource-limits). In Stellar's protocol 30 host, on a new token:

| | The instance afterwards | A mint to a new address after that |
|---|---|---|
| `approve` with a spender of 21,704 bytes | 65,528 bytes | would make it 65,592, refused |
| `approve` with a spender of 21,712 bytes | would be 65,552, refused | |
| `burn_from` with a `from` of 65,300 bytes | 65,512 bytes | would make it 65,576, refused |

The refusals are what `tests/hostcheck --network` says, which applies the network's limit. The host by itself does not know it. The first of these calls costs 204,874,306 stroops there, about 20 XLM, and an ordinary first `approve` 42,241,648. None of it was tried on a network.

Checking the values is not enough. Every ordinary balance adds 64 bytes to the instance and every ordinary approval 340, so `shared.wat`, which refuses such values, fills up as well, only more slowly. `compact`, `compact-keepzero` and `p30` refuse them too.

[`token/token.wat`](../token/token.wat) keeps each balance and each approval in entries of their own, so its instance does not grow. It also refuses the values. [Storage details](../token/STORAGE.md) say what that costs.

## Tests, and what they do not show

- **The current token:** [`token/test.py`](../token/test.py), in the protocol 30 host with the network's limits. [What it covers](../token/STORAGE.md#checks). [`token/test_shared.py`](../token/test_shared.py) does the same for `shared.wat`.
- **brson's fuzzer, unchanged** (commit `6f9a96bae084266e1cf9ba735260b7774d1d71f2`): `fable-core.wasm`, `fable-full.wasm` and `compact.wasm` pass 20,419 inputs in the protocol 20 host: 419 directed ones, 15,000 from a model and 5,000 from random bytes. For `fable-core.wasm` that is about 350,000 calls and 90,200 jumps in time. `fable-core.wasm` and `compact.wasm` also ran in libFuzzer. `p30.wasm` passed a version of the fuzzer for protocol 30. The fuzzer has no license, so it is not copied here. Cargo fetches that commit for `legacy/tweet-token/tests/harness`.
- **What the fuzzer misses.** It never asks that a call works, so a contract that refuses everything passes. Its check for minting without agreement is commented out. It looks at no events, and at nothing that is not an address where one belongs. So `legacy/tweet-token/tests/harness` reports a pass in which nothing worked, and makes 11 more checks. `fable-full` and `compact` pass all of them, `fable-core` all but the one for events.
- **Crafted values:** `legacy/tweet-token/tests/xaudit` has 12 checks that have to pass and 5 that only inform. `fable-core`, `fable-full`, `compact` and `compact-keepzero` pass the 12. It did not look at spenders and `from`s that are not addresses, which is why the finding above got past it. `compact` and `compact-keepzero` were also tried with 300 forged values. That test is not in this repository.
- **On testnet:** all of them but `compact-keepzero` and `trap`, see [`legacy/TESTNET.md`](../legacy/TESTNET.md) and [spec/16](16-testnet.md). None on mainnet.

## Reproduce

```sh
(cd tests/hostcheck && cargo build --release) && (cd site && npm ci)
python3 token/test.py size random crafted entries
(cd legacy/tweet-token && ./build.sh && shasum -a 256 -c SHA256SUMS)   # builds fable-core and fable-full, and compares all
```

The page with the token, which runs it in the browser:

```sh
cd site && npm ci && node server.mjs
```
