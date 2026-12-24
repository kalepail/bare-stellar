# 15. A tweet-sized Soroban token

> The original post is preserved as [`token/published.wat`](../token/published.wat). The current per-entry contract is [`token/token.wat`](../token/token.wat). The other builds, tools, and harness are in [`legacy/tweet-token`](../legacy/tweet-token).

## Oversized storage finding (December 2026)

The exact posted bytes are preserved in [`token/published.wat`](../token/published.wat). Their `approve` function accepts an arbitrary Soroban value as `spender`, including `Bytes`. It stores that value three times in the contract instance, as the allowance key, the expiration key, and the expiration key's nested map. A signed call with a 21,704-byte `Bytes` spender, zero amount, and zero expiration succeeded in the local Protocol 30 host and wrote a 65,528-byte instance. That fits the [65,536-byte contract data entry limit](https://developers.stellar.org/docs/build/guides/fees/resource-limits). A subsequent mint to a new address produced a 65,592-byte instance in the local host, above that network limit. The local host does not enforce this entry-size limit, so those observations do not establish a successful mainnet attack. The screenshot's 21,712-byte input produced a 65,552-byte entry locally, also above the network limit. The claimed 18 XLM cost has not been measured here.

A separate route uses zero-amount `burn_from` with an arbitrary `from` value. A signed call from account 8 with a 65,300-byte `Bytes` value as `from` succeeded locally and wrote a 65,512-byte instance. A following mint to a new address produced a 65,576-byte instance locally. `transfer_from` reaches the same debit function. These calls need no victim authorization. Even after rejecting malformed values, valid addresses can accumulate in the single instance entry through ordinary approvals. The network size cap still limits that entry, so the design remains unsuitable for unrestricted use.

[`token/token.wat`](../token/token.wat) validates both `approve`'s spender and `burn_from`'s source before either malformed value is stored. `transfer_from` shares the latter path. It puts each balance and approval in separate persistent entries, leaving the instance bounded. It compiles to 677 bytes and standard Brotli packs it into 384 bytes, or 280 weighted X characters. The site runs this build after checking its SHA-256 digest. Its X link opens the historical post; the site never fetches that post, and requests for `published.*` return 404. [`token/test.py`](../token/test.py) exercises the current contract with the native Protocol 30 host, while [`token/test_shared.py`](../token/test_shared.py) retains the earlier shared-instance checks. [Storage details](../token/STORAGE.md) explain the expiry and rent tradeoff.

In December 2023, replying to a 66-byte Base64 Soroban contract post (`x.com/kalepail/status/1738301249349472546`), Tomer Weller issued a challenge (`x.com/tomerweller/status/1738312351345254746`):

> *"Your next challenge is demonstrate a tweet-sized token implementation that passes @NewbieBrian's token fuzzer. Godspeed :)"*

`@NewbieBrian`'s token fuzzer is [`brson/soroban-token-fuzzer`](https://github.com/brson/soroban-token-fuzzer) (`6f9a96b`), which tests the 10-method SEP-41 `TokenInterface` plus `mint`, full `i128` arithmetic (including `i128::MIN` and `i128::MAX`), real Account and Contract authorization, allowance expiry, multi-day ledger advances, and zero-amount `transfer_from` temporary-storage TTL invariants.

The current contract is in `token/` and its page in `site/`. The earlier builds compared below are in `legacy/tweet-token/`, and their test harnesses in `legacy/tweet-token/tests/`.

## Result

| Build | Raw WASM | Standard Brotli (`Base2048`) | General `wirepack` (`Base2048`) | Fuzzer | Audits |
|---|---:|---:|---:|---|---|
| `p30-core.wasm` (`p30-core.wat`, P30 `__constructor` + CAP-67/CAP-84 `MuxedAddress`, no events) | **676 B** | **383 B / 279 X chars** | 243 B / 177 X chars | Protocol 30 fuzzer and host checks; [PR #16](https://github.com/brson/soroban-token-fuzzer/pull/16) adds the Protocol 30 test path | Crafted security + `M...`/`W...`/plain mux matrix + P30 `hostcheck` + live testnet |
| `fable-core.wasm` (P20/P30, no events) | **649 B** | **374 B / 272 X chars** | 243 B / 177 X chars (`_` init) | PASS 20,419 unmodified P20 + `MODEL=1` libFuzzer | 10/10 non-event Opus + 17/17 `xaudit` + P30 `hostcheck` |
| `fable-full.wasm` (SEP-41 events) | **780 B** | 455 B / 331 X chars | **281 B / 205 X chars** (`_` init) | PASS 20,419 unmodified P20 | **11/11** Opus + 17/17 `xaudit` + P30 `hostcheck` |
| `compact.wasm` (events, zero-delete, deployer-bound init) | 908 B | 572 B / 416 X chars | **338 B / 246 X chars** (270 labeled) | PASS 20,419 unmodified P20 + libFuzzer | **11/11** Opus + 300-row forged-Val matrix |
| `p30.wasm` (P30 `__constructor` + muxed events) | 1,041 B | 699 B (DEFLATE) | **367 B / 267 X chars** (280 labeled) | PASS P30 fuzzer + P30 enforcing host | Verified on P30 host + muxed event XDR |

- **`fable-core.tweet.txt`** is **272 characters** (`twitter-text@3.1.0`: `weightedLength: 272, valid: true`, NFC-stable, zero URLs), compressed with `brotli -q 11 -w 16 -o fable-core.br fable-core.wasm` (note: `-w 22` produces 375 B; `-w 16` produces 374 B). Decoding with stock `base2048` and `brotli -d` reproduces `fable-core.wasm` (`sha256: ed8cbfaa186123d3c0ffc36067a62392636aa2fa80ede4922323a83d6d99b709`) with **zero custom codec**.
- **`p30-core.tweet.txt`** ([posted live on X](https://x.com/kalepail/status/2136113908167365118) in reply to Tomer Weller's dare) is **279 characters** (`twitter-text@3.1.0`: `weightedLength: 279, valid: true`, NFC-stable, zero URLs), compiled straight from [published.wat](../token/published.wat) with stock `wat2wasm` (byte-identical **676 B**, `sha256: 0e05a7b91fc3a41c5cae098298dc0b1407283ef283459ba149d89f2879e85b1b`, protocol `30`) with **no custom compiler**, **no `opt.py`**, and **zero custom codec** (`brotli -q 11 -w 16 -o p30-core.br p30-core.wasm` → **383 B**). It adds CAP-58 atomic `__constructor(admin)` and muxed `transfer` destinations (`M...` per CAP-67, `W...` per CAP-84, and plain `Address`), tested with our Protocol 30 fuzzer branch. [PR #16](https://github.com/brson/soroban-token-fuzzer/pull/16) provides that test path; it is not a claim of 20,000 passing inputs for this token.

## Exact lower bounds

1. **Plain Base64 (210-byte cap in 280 chars) is mathematically impossible.**
   - Unavoidable static framing for the 11 exports (`allowance`, `approve`, `balance`, `transfer`, `transfer_from`, `burn`, `burn_from`, `decimals`, `name`, `symbol`, `mint`) at their 5 distinct host ABI arities (`0..4` `i64` params → `i64`): 8B header + 32B `contractenvmetav0` + 33B type section + 115B export section = **188 bytes** before any import, function, or instruction.
   - Minimizing over `d` defined bodies and `h` host imports covering all 5 arities (`5d + 6h + 6[d>0] + 3[h>0]`) gives an exact unconditional floor of **219 bytes** (`legacy/tweet-token/trap.wasm`, 292 Base64 chars), which traps on every call.
   - A direct-storage semantic lower bound is **355 bytes**.
2. **Delegating to a built-in Stellar Asset Contract (SAC) cannot pass.**
   `mock_auths_for_command` signs root invocations for the token contract with empty `sub_invocations`, so any child SAC calling `require_auth` on the user fails authorization.
3. **X weight-1 Unicode capacity.**
   Under `twitter-text` v3, code points in `U+0000..U+10FF` have weight 1 (280 chars max). Stock `Base2048` packs 11 bits per weight-1 char → **385 bytes** in 280 chars. Standard Brotli quality 11 on `fable-core.wasm` reaches **374 bytes** (272 chars).

## How `fable-core.wasm` fits in 649 bytes (374 bytes Brotli)

All state lives in instance storage (`StorageType = 2`), so a single `l.8` (`extend_current_contract_instance_and_code_ttl`) in `$akey` keeps the contract code, balances, allowances, and admin alive across multi-day ledger advances while never writing temporary storage (passing `check_for_zero_allowance_bug`).

- **13 host imports:** `l._`, `l.0`, `l.1`, `l.8`, `x.8`, `x.3`, `a.0`, `a.2`, `m._`, `m.0`, `i.6`, `i.7`, `i.8` (`fable-full.wasm` swaps `m._`/`m.0` for `v._`/`v.6` and adds `x.1` for SEP-41 events).
- **One arithmetic routine (`$delta`):** Computes `((balance ^ mask) + n) ^ mask` on two 64-bit limbs (`mask = 0` for credit, `-1` for debit) for full 128-bit signed range.
- **Errors folded into `StorageType`:** OR-ing `(result_hi | n_hi) >>> 63` into `2` turns negative amounts, overdrafts, or `i128::MAX` overflows into invalid `StorageType = 3`, causing `put_contract_data` to fail atomically with rollback — no branches, no `unreachable`, no `div_u`.
- **Return-value chaining & zero locals:** `require_auth` and `put` return `Void` (`Val = 2 = StorageType::Instance`), feeding directly into the next `put`. Helpers take an ignored first parameter (reused as scratch) so no function declares locals.
- **Self-validating `approve`:** Writes amount and expiry, debits the amount back out through `$akey` + `$delta` (rejecting negative/non-`i128` amounts and past-expired non-zero approvals), then restores the amount.
- **Branchless expiry:** `$akey` calls `l.8(x.8(), x.8())` (returning `Void = 2`) and `select`s between allowance key `K` and `Void` (always 0) when `exp < seq`.
- **13-byte one-shot init (`""`):** Uses `read(false) ^ 9` as `StorageType` (`11 ^ 9 = 2` only while unset; invalid afterwards).
- **Credit type-check fix:** Without type-checking `to`, `transfer(me, to = Map{victim: me}, n)` could forge an allowance entry. `$credit` runs `a.2` (`address_to_strkey`) on `to` before writing (4 bytes), closing the attack; verified by `xaudit`.
- **Protocol 0 metadata + layout search:** `contractenvmetav0` declares protocol 0 (`00 * 12`), accepted by both P20 (`20.2.2`) and P30 (`30.0.1`) hosts. Reordering section indices via simulated annealing (`opt.py`) preserves raw bytes and behavior while cutting Brotli from 399B to **374B**.
- **Protocol 30 in plain WAT (`p30-core.wat`, 676 B → 383 B Brotli → 279 X chars):** Replacing `""` with CAP-58 `__constructor(admin)` and adding CAP-67/CAP-84 `MuxedAddress` (`a.4` `get_address_from_muxed_address` branched on `i64.ctz; i64.eqz` so odd tag `77` stays `Address` and even tag `78` unwraps `MuxedAddress`) requires `protocol >= 23`, declared directly via `(@custom "contractenvmetav0" ...)` for protocol `30` so stock `wat2wasm p30-core.wat -o p30-core.wasm` reproduces the exact 676 B binary with no custom compiler or post-processing. Two Huffman-table savings keep standard Brotli at **383 B**: checking `approve`'s `u32` expiry via `$bump($exp, $max)` (eliminating one-off `i64.extend32_s` while matching native SAC's max live-until ledger cap) and using `i64.shr_s` instead of `i64.shr_u` in `$delta`'s sign check (eliminating one-off `shr_u`), combined with declaration order tuned for Brotli compression.

## Verification & fuzzer caveats

- **Audit scope:** Daybreak Blue's 300-row forged-Val matrix audited **Astra's** larger tokens (`compact.wasm` and `compact-keepzero.wasm`), not Fable's. Fable's `fable-core.wasm` and `fable-full.wasm` were audited by Fable's 17-row `xaudit` crafted-input suite and Opus's 11-row audit + harness.
- **Unmodified `brson/soroban-token-fuzzer`:** Both `fable-core.wasm` and `fable-full.wasm` pass 20,419 inputs (419 directed + 15,000 model-biased + 5,000 raw-bytes; ~300k method invocations, 90,200 keep-alive hops). `fable-core.wasm` also ran clean under `MODEL=1` libFuzzer. `brson/soroban-token-fuzzer` has no license and is not copied into this repository; clone commit `6f9a96bae084266e1cf9ba735260b7774d1d71f2` (or let Cargo fetch that exact revision via `legacy/tweet-token/tests/harness/Cargo.toml`).
- **What `fuzz_token` misses:** `fuzz_token` never requires a mutator to succeed (a 278-byte reject-all contract passes vacuously), comments out the unauthorized-mint check, and does not assert events or crafted non-Address inputs. Our harness (`legacy/tweet-token/tests/harness`) flags vacuous passes, runs 11 extra audit checks, and `legacy/tweet-token/tests/xaudit` runs 17 crafted-input adversarial checks.
- **Do not use for real money:** This is a size experiment. The earlier builds keep every balance and approval in instance storage, so the size limit of that one ledger entry caps how many they can hold; `""(admin)` is unauthenticated one-shot (deploy and initialize atomically, or use Astra's 908B `compact.wasm` with deployer-bound `i(admin, salt)`); all five have run on testnet ([spec/16](16-testnet.md#the-tweet-sized-tokens), and [the posted one](16-testnet.md#the-posted-tweet-p30-core)), and none on mainnet.

## Reproduce

```sh
NODE_PATH=site/node_modules python3 token/test.py size random crafted entries
cd legacy/tweet-token && ./build.sh && shasum -a 256 -c SHA256SUMS   # the older ones
```

Run the interactive browser verifier:

```sh
cd site && npm install && node server.mjs
```
