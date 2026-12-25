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

That fuzzer is [`brson/soroban-token-fuzzer`](https://github.com/brson/soroban-token-fuzzer). It tests the ten functions of SEP-41 and `mint`, all of `i128` with both ends, real agreement from accounts and contracts, approvals that end, days that pass, and `transfer_from` of zero. It is made for protocol 20, whose host refuses this token. [PR #16](https://github.com/brson/soroban-token-fuzzer/pull/16), open on 2026-12-24, brings it to protocol 30 and has this very token among its tests. 20,000 random inputs on 2026-12-25: a third of them got as far as using it, and none failed. What was run besides is [`token/test.py`](../token/test.py).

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
   - Minimizing over `d` defined bodies and `h` host imports covering all 5 arities (`5d + 6h + 6[d>0] + 3[h>0]`) gives an exact unconditional floor of **219 bytes** (292 Base64 chars), of a module that traps on every call.
   - A direct-storage semantic lower bound is **355 bytes**.
2. **Delegating to a built-in Stellar Asset Contract (SAC) cannot pass.**
   `mock_auths_for_command` signs root invocations for the token contract with empty `sub_invocations`, so any child SAC calling `require_auth` on the user fails authorization.
3. **X weight-1 Unicode capacity.**
   Under `twitter-text` v3, code points in `U+0000..U+10FF` have weight 1 (280 chars max). Stock `Base2048` packs 11 bits per weight-1 char → **385 bytes** in 280 chars. The current token's 382 bytes leave room for three more.

## Tests, and what they do not show

- [`token/test.py`](../token/test.py), in the protocol 30 host with the network's limits. [What it covers](../token/STORAGE.md#checks).
- **On testnet:** [spec/16](16-testnet.md). Not on mainnet.
- brson's fuzzer runs it only with that update, and misses much. It never asks that a call works, so a contract that refuses everything passes, and it passes nothing but addresses where one belongs.

## Reproduce

```sh
(cd tests/hostcheck && cargo build --release) && (cd site && npm ci)
python3 token/test.py
```

The page with the token, which runs it in the browser:

```sh
cd site && npm ci && node server.mjs
```
