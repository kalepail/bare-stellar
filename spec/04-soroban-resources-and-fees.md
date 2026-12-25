# 04. Soroban resources and fees without simulation

Scope: compute the footprint, `SorobanResources` and `resourceFee` for upload, create and invoke on testnet, protocol 30, with no RPC.

How each statement is backed:

- **[src]**: read in source, cited as file:line.
- **[host]**: executed locally in the exact p30 host that stellar-core v30.0.0 links, enforcing mode, with live testnet cost parameters.
- **[oracle]**: compared with the public testnet RPC (`simulateTransaction`, `getLedgerEntries`). The product must not depend on it.
- **[live]**: compared with what testnet charged for real transactions.

Path prefixes, all under `reference/`, clones that are not checked in:

| Prefix | Path |
|---|---|
| `core/` | `stellar-core/src/` (tag v30.0.0) |
| `env/` | `rs-soroban-env/soroban-env-host/src/` (v30.0.1) |
| `sim/` | `rs-soroban-env/soroban-simulation/src/` |
| `xdr/` | `stellar-core/src/protocol-curr/xdr/` |

`env/fees.rs` is byte-identical to core's embedded copy. The other host files that differ do so in recording mode, default cost constants and declared-size tables, not in enforcing-mode logic.

---

## 0. Short version

1. `tx.fee = resourceFee + inclusionFee`. `resourceFee` must cover a non-refundable part (computed from what you **declare**) plus a refundable part (rent + events, computed from what **happens**).
2. For a small contract, rent on the code entry is nearly the whole cost: 636,035 of 639,124 stroops for a 100-byte wasm, at the lowest rent rate there is. A 100-byte wasm is billed as 19,587 bytes.
3. The rent rate is not a constant in config. It is derived from a moving average of network state size, which moves every 64 ledgers, and from settings that change by vote. On 2026-12-25 UTC it was 1000, the floor, on testnet and mainnet; two days earlier testnet's was 1957. Compute it from fresh ledger state right before signing.
4. Live Soroban entries cost zero disk reads. `diskReadBytes = 0` is correct for upload, create and invoke unless an entry is archived or classic.
5. `writeBytes` must cover the full final size of **every** existing key in `readWrite`, even untouched ones.
6. Over-declaring instructions is cheap (300 stroops per extra million). Under-declaring fails the transaction and still costs the non-refundable fee.
7. Simulation (and so most published numbers) assumes the wasm is already in the module cache. In the same ledger as the upload it is not, and an invoke can cost several times more CPU.

---

## 1. Resource fee formula

All arithmetic is signed 64-bit, saturating. `ceil_div(a,b)` rounds up. Source: `env/fees.rs:149-205`, `418-421`; constants `env/fees.rs:9-23`.

```
fee_inc(v, rate, inc) = ceil_div(v * rate, inc)

non_refundable =
    fee_inc(instructions,   feeRatePerInstructionsIncrement, 10000)
  + feeDiskReadLedgerEntry * diskReadEntries
  + feeWriteLedgerEntry    * count(readWrite)
  + fee_inc(diskReadBytes,  feeDiskRead1KB,    1024)
  + fee_inc(writeBytes,     feeWrite1KB,       1024)     // ConfigSetting 15, flat rate
  + fee_inc(txSize + 300,   feeHistorical1KB,  1024)     // 300 = TX_BASE_RESULT_SIZE
  + fee_inc(txSize,         feeTxSize1KB,      1024)

refundable =
    fee_inc(eventsAndReturnValueBytes, feeContractEvents1KB, 1024)
  + rent_fee                                             // section 2
```

Each term is rounded up separately, then summed.

| Input | Value used | Basis | Source |
|---|---|---|---|
| instructions, diskReadBytes, writeBytes | declared fields | declared | `core/transactions/TransactionFrame.cpp:1085-1121` |
| diskReadEntries | classic keys in RO+RW, plus `archivedSorobanEntries.size()` | declared | same file `:68-102` |
| write entries | `readWrite.size()` | declared | same file `:1108-1109` |
| txSize | XDR size of the whole `TransactionEnvelope`, signatures included | actual | same file `:2637-2641` |
| events | contract event XDR + return value `ScVal` XDR | actual, refundable | `core/transactions/InvokeHostFunctionOpFrame.cpp:865-899` |
| rent | rent changes after execution | actual, refundable | `env/e2e_invoke.rs:385-422` |

Unused instructions, write bytes and so on are **not** refunded.

`feeWrite1KB` comes from ConfigSetting 15 since protocol 23. The rent rate is a different number (`core/ledger/NetworkConfig.cpp:2999-3034`).

### 1.1 How `fee`, `resourceFee` and inclusion fee relate

```
inclusionFee = tx.fee - sorobanData.resourceFee                 TransactionFrame.cpp:379-392
charged up front = resourceFee + min(inclusionFee, baseFee * ops)                  :395-425
max_refundable = resourceFee - non_refundable                                    :2070-2072
refund = max_refundable - (rent + events), after the whole tx set applies        :2591-2625
```

Checks before inclusion. A failure here costs nothing:

- `0 <= resourceFee <= 2^50` (`TransactionFrame.cpp:65`, `:1784`).
- `resourceFee <= tx.fee` (`:1345`), else `txSOROBAN_INVALID`.
- `resourceFee >= non_refundable`, with events = 0 (`:1370-1381`), else `txSOROBAN_INVALID`. **Rent is not checked here.**
- `inclusionFee >= baseFee * max(1, ops)` (`:1460`; `TransactionUtils.cpp:1999-2009`), else `txINSUFFICIENT_FEE`. Base fee is 100, one operation, so the minimum is 100 stroops.

`tx.fee` is a `uint32`, so the hard ceiling is 4,294,967,295 stroops.

At apply time, `rent + events > max_refundable` gives `INVOKE_HOST_FUNCTION_INSUFFICIENT_REFUNDABLE_FEE` (`core/transactions/MutableTransactionResult.cpp:39-80`; `InvokeHostFunctionOpFrame.cpp:914-928`).

On any apply failure the consumed refundable amount is reset, so all of `max_refundable` comes back. The non-refundable fee and inclusion fee are lost, and the sequence number is consumed (`MutableTransactionResult.cpp:147-165`).

The account must hold the full up-front amount even though part of it returns.

---

## 2. Rent

### 2.1 Rent rate per 1 KB

Source: `env/fees.rs:245-280`; inputs `core/ledger/NetworkConfig.cpp:2154-2182`, `3037-3051`.

```
state  = floor(sum(window) / len(window))                  // ConfigSetting 12
mult   = max(high - low, 0)                                // ConfigSetting 2 (low is negative on testnet)
if state < target:
    rate = ceil_div(mult * state, target) + low
else:
    rate = high + ceil_div(mult * (state - target) * growthFactor, target)
rate = max(rate, 1000)
```

The window gets a new sample when `ledgerSeq % 64 == 0`, dropping the oldest (`NetworkConfig.cpp:2492-2532`). The new rate applies from the next ledger.

| state (bytes) | rate (stroops/KB) |
|---|---|
| up to 8,666,666,666 | 1000, the floor |
| 9.0e9 | 1693 |
| 10.0e9 | 3770 |
| 11.0e9 | 5847 |
| 12.0e9 | 7924 |
| 13.0e9 (target) | 10000 |
| 13.5e9 | 5,202,308 |

This is for testnet's target of 13e9, which a vote set in ledger 6,406,590 (2026-12-23); before, it was 11e9. The average was 8,283,951,097 at ledger 6,428,950 (2026-12-25 UTC). Past the target, growth factor 5000 makes rent practically unaffordable, and uploads stop being realistic.

Each ledger's rate is also in its public file (`spec/18`), as `sorobanFeeWrite1KB` in `LedgerCloseMetaExtV1`. It was 1000 in 100 ledgers of each network [live].

### 2.2 Entry size for rent

`env/e2e_invoke.rs:432-448`, `core/ledger/LedgerTypeUtils.cpp:52-89`.

- ContractData (instance, persistent, temporary): XDR size of the full `LedgerEntry`.
- ContractCode: XDR size of the full `LedgerEntry` **plus** the parsed module's memory cost.

Module memory cost (`env/vm/parsed_module.rs:155-210`), using the **memory** cost table (ConfigSetting 7) and the code entry's `costInputs`:

```
mem(t, n) = const[t] + ((linear[t] * n) >> 7)

  mem(23, nInstructions) + mem(24, nFunctions)    + mem(25, nGlobals)
+ mem(26, nTableEntries) + mem(27, nTypes)        + mem(28, nDataSegments)
+ mem(29, nElemSegments) + mem(30, nImports)      + mem(31, nExports)
+ mem(32, nDataSegmentBytes)
```

On testnet `const[23]` alone is 17,564 bytes. That is the floor for any contract. Counting rules are in section 4.2.

### 2.3 Rent for one entry

`env/fees.rs:333-416`. `cur` is the ledger being closed.

```
part(size, ledgers) = ceil_div(size * rate * ledgers, 1024 * denom)
    denom = persistentRentRateDenominator   (persistent data, instance, code)
          | tempRentRateDenominator         (temporary data)

is_new = (old_size == 0 && old_live_until == 0)

fee = 0
ext = new_live_until - (is_new ? cur - 1 : old_live_until)
if ext >= 0:                       fee += part(new_size, ext)
if !is_new && old_live_until >= cur && new_size >= old_size:
                                   fee += part(new_size - old_size, old_live_until - cur + 1)
if ContractCode:                   fee = ceil_div(fee, 3)
```

Entries that are neither extended nor grown are skipped (`env/e2e_invoke.rs:400-405`). Shrinking gives no credit.

Then once per transaction (`env/fees.rs:306-318`), with `k` = entries whose live-until increased:

```
rent_fee = sum(fee) + feeWriteLedgerEntry * k + ceil_div(48 * k * feeWrite1KB, 1024)
```

This TTL-write charge is part of the **refundable** fee. TTL entries are never in the footprint and never count toward `writeBytes`.

Overflow: with live values, all products fit in `int64`, so no 128-bit division is needed. The reference uses `i128` in 2.1 and saturating `i64` in 2.3. Saturate rather than wrap.

### 2.4 Minimum TTLs

`env/ledger_info.rs` (`min_live_until_ledger_checked`), ConfigSetting 10:

```
live_until(new) = cur + minTTL - 1      so a new entry pays for exactly minTTL ledgers
```

| Kind | minTTL | About (5 s ledgers) |
|---|---|---|
| Code, instance, persistent | 120,960 | 7 days |
| Temporary | 720 | 1 hour |
| Maximum, any | 3,110,400 | 180 days |

**These are testnet's values. Mainnet differs** (read from both networks' settings on 2026-12-25 UTC with `stellar network settings --internal`; both can change by vote):

| | testnet | mainnet |
|---|---|---|
| Persistent minimum | 120,960 (7 days) | **2,073,600 (120 days)** |
| Temporary minimum | 720 | 17,280 |
| State size, of target | 8.28 GB of 13 GB | 1.74 GB of 3 GB |
| Rent rate per KB (2.1) | 1,000, the floor | 1,000, the floor |

So a new contract on mainnet pays about 17 times testnet's rent, for 17 times the life.

An entry is live while `liveUntilLedgerSeq >= ledgerSeq` (`core/ledger/LedgerTypeUtils.cpp:18-22`). TTL key = `LedgerKey{TTL, sha256(XDR(LedgerKey))}` (`:31-38`).

Upload and create do not extend anything beyond the minimum. To live longer, use `ExtendFootprintTTLOp`: keys in `readOnly`, `readWrite` empty, `extendTo <= maxEntryTTL - 1`, new live-until = `cur + extendTo` (`core/transactions/ExtendFootprintTTLOpFrame.cpp:126-205`, `322-366`). Extending the 100-byte code by another 120,960 ledgers costs the same rent as the upload.

---

## 3. Declaring resources by hand

### 3.1 Footprints [host] [oracle for upload, create, read-only invoke]

`CODE = LedgerKey{CONTRACT_CODE, sha256(wasm)}` (36 bytes).
`INST = LedgerKey{CONTRACT_DATA, contract, SCV_LEDGER_KEY_CONTRACT_INSTANCE, PERSISTENT}` (48 bytes).
`DATA = LedgerKey{CONTRACT_DATA, contract, key, durability}`.

| Operation | readOnly | readWrite |
|---|---|---|
| Upload | none | CODE |
| Create (deployer = tx source) | CODE | INST |
| Invoke, no storage | CODE, INST | none |
| Invoke, writes instance storage | CODE | INST |
| Invoke, writes persistent or temporary key | CODE, INST | DATA |

- Include a key you only probe with `has`, even if it does not exist.
- A key may appear once across both lists, else `txSOROBAN_INVALID` (`TransactionFrame.cpp:1385-1413`).
- The source account is **not** in the footprint for create when the auth entry uses `SOROBAN_CREDENTIALS_SOURCE_ACCOUNT`. An auth entry is still required; with an empty auth list the host returns `Error(Auth, InvalidAction)` [host].
- Address credentials would add an account key (classic, so a disk read) and a nonce key.
- Allowed key types: ACCOUNT, TRUSTLINE, CONTRACT_DATA, CONTRACT_CODE. TTL and CONFIG_SETTING are rejected (`TransactionFrame.cpp:842-885`).

Envelope constraints that also give `txSOROBAN_INVALID`: memo must be NONE and neither tx nor op source may be muxed (`TransactionFrame.cpp:341-370`, `1315-1328`).

### 3.2 Entry and key sizes

Sizes are XDR sizes of the full `LedgerEntry` (`lastModifiedLedgerSeq` + data + ext). Keys are not counted.

```
ContractCode LedgerEntry = 100 + pad4(wasm_len)                  // with costInputs (ext v1)
ContractData LedgerEntry = 56 + xdr(key) + xdr(val)
ContractData LedgerKey   = 44 + xdr(key)
instance entry, empty storage = 104
instance entry, with storage  = 108 + sum(xdr(k) + xdr(v))
```

Common ScVals: U32 8, Symbol `8 + pad4(len)`, Bytes(32) 40, contract Address 40.

Largest uploadable wasm is **130,972** bytes, not 131,072: the limit is applied to the whole entry as well (`core/transactions/TransactionUtils.cpp:2012-2027`).

Envelope size for one operation, one ed25519 signature, time bounds set, no memo:

```
txSize = 208 + body + auth + sum(xdr(RO keys)) + sum(xdr(RW keys))

upload body = 4 + pad4(wasm_len)
create body = 112 (address preimage + wasm executable),  auth = 124
invoke body = 36 + (4 + pad4(name_len)) + 4 + args
```

`PRECOND_NONE` saves 16 bytes. Ledger bounds in `PRECOND_V2`, which this repository's client uses, take 28 more. Marking `n` archived entries adds `4 + 4n`. All resource fields are fixed width, so changing their values does not change the size.

### 3.3 Disk reads

Live Soroban entries are in memory and are not metered (`InvokeHostFunctionOpFrame.cpp:620-633`). Only these count:

- classic keys (ACCOUNT, TRUSTLINE), by entry size;
- archived entries being auto-restored, by entry size (`:361-381`, `:1174-1230`).

So `diskReadBytes = 0` for all the standard cases.

### 3.4 Write bytes

`writeBytes >= sum of final LedgerEntry XDR sizes over every readWrite key that exists after execution`, TTL entries excluded (`InvokeHostFunctionOpFrame.cpp:766-815`). The host returns RW entries whether or not they changed (`env/e2e_invoke.rs:311-340`; `core/rust/src/soroban_proto_any.rs:238-279`). Use the new size, including growth. Deleted entries count 0.

### 3.5 Zero values and mistakes

There is no minimum on any resource field (`TransactionFrame.cpp:756-973`). `diskReadBytes = 0` and `writeBytes = 0` are valid. `instructions = 0` passes validation, but any host function then fails.

| Mistake | Result | Cost |
|---|---|---|
| Any limit in section 5 exceeded, duplicate key, bad key type | `txSOROBAN_INVALID` | none |
| resourceFee below non-refundable | `txSOROBAN_INVALID` | none |
| instructions too low | `RESOURCE_LIMIT_EXCEEDED` (`InvokeHostFunctionOpFrame.cpp:735-745`) | non-refundable + inclusion |
| writeBytes or diskReadBytes too low | `RESOURCE_LIMIT_EXCEEDED` | same |
| key missing, or written key in readOnly | host `Error(Storage, ExceededLimit)` [host], surfaces as `TRAPPED` (`:757-760`) | same |
| refundable part too small | `INSUFFICIENT_REFUNDABLE_FEE` | same |
| archived entry not marked | `ENTRY_ARCHIVED` (`:1291`) | same |

Cost of over-declaring (live values, never refunded):

| Extra declared | Stroops |
|---|---|
| 1,000,000 instructions | 300 |
| 1024 write bytes | 437 |
| 1 readWrite key | 1250, plus its size in writeBytes |
| 1 archived marker | 781 |
| refundable headroom | 0 (returned) |

Moving a read-only key to `readWrite` also makes the transaction conflict with every other user of that contract.

---

## 4. Instructions

### 4.1 Cost model

`env/budget/model.rs:116-133`, tables in ConfigSettings 6 (cpu) and 7 (memory), indexed by `ContractCostType`:

```
cost(t, iterations, input) = const[t]*iterations + ((linear[t]*input*iterations) >> 7)
```

The linear term is dropped when a charge has no input. Each wasm instruction costs fuel (base 1, entity 3, load 2, store 1, call 67; `env/budget/wasmi_helper.rs:126-134`) and each fuel unit costs `const[0]` = 4 cpu.

### 4.2 `ContractCodeCostInputs`

Computed at upload and stored in the code entry (`env/vm/parsed_module.rs:515-716`):

- `nInstructions`: every operator in every body, including each `end`. `br_table` also adds its target count.
- `nFunctions`, `nGlobals`, `nTypes`, `nImports`, `nExports`, `nElemSegments`: section counts. `nFunctions` excludes imports.
- `nTableEntries`: initial table size.
- `nDataSegments`: data segments **plus the number of custom sections**.
- `nDataSegmentBytes`: data bytes **plus custom section name and payload bytes** (`:707-713`).

Every wasm needs a `contractenvmetav0` custom section holding XDR `{0, protocol, preRelease}` (12 bytes), with protocol <= 30 and preRelease 0 (`:308-387`, `:458-486`). It contributes 1 segment and 29 bytes.

### 4.3 Upload

Charges: `VmInstantiation(wasm_len)` **twice**, `VmCachedInstantiation(wasm_len)` once (`env/host/lifecycle.rs:344-355`; `parsed_module.rs:29-34`, `81-95`), plus hashing and XDR. The result depends only on wasm length.

Upper bound, checked against 12 sizes from 71 to 120,000 bytes [host]:

```
upload_cpu <= 930,000 + 843 * wasm_len       // covers both first upload and re-upload
```

### 4.4 Create and invoke

```
parse(ci) = sum over types 23..32 of cost(t, 1, n)         // same order as 2.2
inst(ci)  = sum over types 33..42; types 33 and 37 use const only
```

(`parsed_module.rs:35-76`, `97-131`.)

- **Module cache hit**: only `inst` is charged.
- **Miss**: `parse + inst`, and the code entry is deserialized. A miss happens when the wasm was uploaded or restored in the same ledger (`env/host/frame.rs:999-1031`). Core adds modules to the cache only at ledger close (`core/ledger/LedgerManagerImpl.cpp:3367-3368`).

Create instantiates the module twice when its env-meta protocol is >= 22: once to read the version, once to look for `__constructor` (`env/host/lifecycle.rs:101-159`; `frame.rs:1093-1118`). Env-meta protocol 21 skips the second and saves about 150,000 instructions on a miss.

Upper bounds assuming a miss, checked on the same 12 sizes plus the counter contracts, with no violations [host]:

```
create_cpu <= 110,000 + 2*(parse + inst) + 36*wasm_len
invoke_cpu <=  75,000 +   (parse + inst) + 36*wasm_len  + 4*fuel + host_calls
```

`host_calls` for the counter (two host calls on first use) was about 17,000 to 25,000. For your own contract, add 10,000 to 15,000 per simple storage call and check it once with `tests/hostcheck`.

Practical rule: declare **2,000,000** for a small upload and **1,000,000** for create and simple invokes. This costs 300 to 600 stroops.

### 4.5 Memory

Peak memory must stay under `txMemoryLimit` (41,943,040). It is not declared. A 120,000-byte upload peaked at 11.9 MB [host].

---

## 5. Limits and config

### 5.1 ConfigSetting entries

`LedgerKey` bytes are `00000008` followed by the ID as a big-endian `uint32`. Example, ID 12: `00000008 0000000c`. IDs: `xdr/Stellar-contract-config-setting.x:391-414`; union `:416-460`.

A stored `LedgerEntry` is `lastModified(4) | type=8(4) | id(4) | body | ext(4)`. RPC returns only `type | id | body`.

Every layout below decoded live entries with zero bytes left over [oracle].

| ID | Body layout | Live values |
|---|---|---|
| 0 | `u32` | contractMaxSizeBytes 131072 |
| 1 | `i64 i64 i64 u32` | ledgerMaxInstructions 580,000,000; txMaxInstructions 400,000,000; feeRatePerInstructionsIncrement 3; txMemoryLimit 41,943,040 |
| 2 | `u32 x8, i64 x6, u32` | see 5.2 |
| 3 | `i64` | feeHistorical1KB 2029 |
| 4 | `u32 i64` | txMaxContractEventsSizeBytes 16384; feeContractEvents1KB 2500 |
| 5 | `u32 u32 i64` | ledgerMaxTxsSizeBytes 864,000; txMaxSizeBytes 132,096; feeTxSize1KB 203 |
| 6 | `u32 n`, then n of `{i32 ext=0, i64 const, i64 linear}` | cpu cost table |
| 7 | same as 6 | memory cost table |
| 8 | `u32` | contractDataKeySizeBytes 250 |
| 9 | `u32` | contractDataEntrySizeBytes 65,536 |
| 10 | `u32 x3, i64 x2, u32 x5` | maxEntryTTL 3,110,400; minTemporaryTTL 720; minPersistentTTL 120,960; persistentRentRateDenominator 1215; tempRentRateDenominator 2430; maxEntriesToArchive 1000; windowSampleSize 30; windowSamplePeriod 64; evictionScanSize 500,000; startingEvictionScanLevel 7 |
| 11 | `u32` | ledgerMaxTxCount 2000 |
| 12 | `u32 n`, then n of `u64` | state size window, n = 30 |
| 14 | `u32` | ledgerMaxDependentTxClusters 3 |
| 15 | `u32 i64` | txMaxFootprintEntries 400; feeWrite1KB 437 |

Needed for fees: 1, 2, 3, 4, 5, 7, 10, 12, 15. Needed for limits: 0, 1, 2, 4, 5, 8, 9, 15. Needed for the instruction bound: 6.

Not needed: 13 (eviction iterator), 16 (SCP timing), 17 to 20 (CAP-77 frozen keys and bypass lists; 17 and 19 were empty on testnet, 18 and 20 were not returned; mainnet has four frozen accounts in 17, on 2026-12-25 UTC). A footprint touching a frozen key fails with `txFROZEN_KEY_ACCESSED` (`TransactionFrame.cpp:1487-1490`).

### 5.2 ConfigSetting 2, in order

| Field | Value |
|---|---|
| ledgerMaxDiskReadEntries | 2000 |
| ledgerMaxDiskReadBytes | 400,000 |
| ledgerMaxWriteLedgerEntries | 2000 |
| ledgerMaxWriteBytes | 297,000 |
| txMaxDiskReadEntries | 200 |
| txMaxDiskReadBytes | 200,000 |
| txMaxWriteLedgerEntries | 200 |
| txMaxWriteBytes | 132,096 |
| feeDiskReadLedgerEntry | 781 |
| feeWriteLedgerEntry | 1250 |
| feeDiskRead1KB | 223 |
| sorobanStateTargetSizeBytes | 13,000,000,000 |
| rentFee1KBSorobanStateSizeLow | -17,000 |
| rentFee1KBSorobanStateSizeHigh | 10,000 |
| sorobanStateRentFeeGrowthFactor | 5000 |

Snapshot of 5.1 to 5.3: testnet ledger 6,428,950 (2026-12-25 UTC). Validators do change these values, the target size last on 2026-12-23. Do not hardcode them. Mainnet's cost tables were the same.

### 5.3 Cost table values used here

cpu `(const, linear)`:

```
 0 WasmInsn (4,0)            1 MemAlloc (434,16)      2 MemCpy (42,16)      3 MemCmp (44,16)
 4 Dispatch (295,0)          5 VisitObj (60,0)        6 ValSer (221,26)     7 ValDeser (331,4369)
 8 Sha256 (3636,7013)       11 VmInst (417482,45712) 12 VmCachedInst (41142,634)
13 InvokeVm (1945,0)
23 (73077,25410)  24 (0,540752)  25 (0,176363)  26 (0,29989)  27 (0,1061449)
28 (0,237336)     29 (0,328476)  30 (0,701845)  31 (0,429383) 32 (0,28)
33 (43030,0)      34 (0,7556)    35 (0,10711)   36 (0,3300)   37 (0,0)
38 (0,23038)      39 (0,42488)   40 (0,828974)  41 (0,297100) 42 (0,14)
```

memory, for section 2.2:

```
23 (17564,6457)   24 (0,47464)   25 (0,13420)   26 (0,6285)   27 (0,64670)
28 (0,29074)      29 (0,48095)   30 (0,103229)  31 (0,36394)  32 (0,257)
```

### 5.4 Per-ledger limits

A transaction set must satisfy the ledger limits as sums over declared values. Instructions are counted as the sum over stages of the largest cluster (`core/herder/TxSetFrame.cpp:1905-1985`).

The set builder tries 1 to 4 stages, each with `ledgerMaxInstructions / stages` per cluster (`core/herder/ParallelTxSetBuilder.cpp:22-29`, `750-757`; `core/main/Config.cpp:350-351`). Declaring under 145,000,000 instructions fits every option.

---

## 6. Worked examples

Rent rate **1000**, one signature, time bounds, no memo, base values from section 5. "Minimum" is the exact fee if every declared value equals actual usage. CPU figures are module cache misses unless noted.

An independent integer model reproduced the host's fee output for every row it was checked on.

**Testnet charges the same** [live]. The model gives the charged fee to the stroop for three first uploads (ledgers 6408692, 6409698 and 6420074: 707,225, 969,257 and 941,235 stroops), two uploads of code that was there already (6424276, 6424278) and a create (6424283: 15,000).

### 6.1 The modules

100-byte constant contract: exports `f() -> U32(42)`, no imports.

```
0061736d010000000105016000017e03020100070501016600000a0b0109004284808080a0050b00
1e11636f6e7472616374656e766d6574617630000000000000001e00000000001b01700000000000
0000000000000000000000000000000000000000
```

sha256 `2619f6f1cbbee4631d99f5e20ade4ea993a1303f0e73cc120daaa93f012807cd`.
costInputs: 2 instructions, 1 function, 1 type, 2 data segments, 1 export, 55 segment bytes.
Rent size: 200 + 19,387 = **19,587**.

144-byte counter contract: `f()` reads symbol key `C`, adds 1, stores it, returns it. Imports `l._`, `l.0`, `l.1`. 22 instructions, 3 types, 3 imports. Rent size **23,790**.

### 6.2 Minimum fees

| Case | Footprint RO / RW | instr | writeBytes | txSize | non-ref | events | rent | **Minimum** |
|---|---|---|---|---|---|---|---|---|
| Upload 100-byte | - / CODE | 1,003,521 | 200 | 348 | 2991 | 98 | 636,035 | **639,124** |
| Upload counter | - / CODE | 1,039,149 | 244 | 392 | 3117 | 98 | 772,244 | **775,459** |
| Create | CODE / INST | 382,096 | 104 | 528 | 3156 | 98 | 11,383 | **14,637** |
| Invoke constant | CODE,INST / - | 210,746 | 0 | 340 | 1401 | 20 | 0 | **1,421** |
| Counter, persistent, first | CODE,INST / DATA | 290,390 | 76 | 396 | 2830 | 20 | 8,660 | **11,510** |
| Counter, persistent, later (cache hit) | same | 158,791 | 76 | 396 | 2790 | 20 | 0 | **2,810** |
| Counter, temporary, first | same | 290,390 | 76 | 396 | 2830 | 20 | 1,293 | **4,143** |
| Counter, instance, first | CODE / INST | 276,828 | 128 | 340 | 2726 | 20 | 2,334 | **5,080** |
| Counter, instance, later (cache hit) | same | 141,507 | 128 | 340 | 2685 | 20 | 0 | **2,705** |

`diskReadBytes = 0` in every row. Instance storage is cheapest for a small counter: it adds 24 bytes to an entry whose rent is already paid.

Rent for the 100-byte upload, step by step:

```
part = ceil(19587 * 1000 * 120960 / (1024 * 1215)) = 1,904,292
code = ceil(1904292 / 3)                           =   634,764
TTL  = 1250 + ceil(48 * 437 / 1024) = 1250 + 21    =     1,271
rent                                               =   636,035
```

At rate 1957 the same upload costs 1,246,593. At rate 10,000 (target state size) it costs 6,351,999.

### 6.3 Recommended declarations

Policy: declare round instruction numbers with 2x or more headroom, declare `writeBytes` exactly (sizes are deterministic), and double the refundable part because the excess is returned.

```
resourceFee = non_refundable(declared) + 2 * (events_fee + rent_fee)
tx.fee      = resourceFee + inclusionFee
```

| Case | instructions | diskReadBytes | writeBytes | resourceFee |
|---|---|---|---|---|
| Upload 100-byte | 2,000,000 | 0 | 200 | 1,275,555 |
| Upload counter | 2,000,000 | 0 | 244 | 1,548,089 |
| Create | 1,000,000 | 0 | 104 | 26,303 |
| Invoke constant | 1,000,000 | 0 | 0 | 1,677 |
| Counter, persistent, first | 1,000,000 | 0 | 76 | 20,402 |
| Counter, persistent, later | 1,000,000 | 0 | 76 | 3,082 |
| Counter, instance, first | 1,000,000 | 0 | 128 | 7,650 |

If you do not know whether the counter exists yet, use the "first" figures. The surplus is refunded.

The 2x margin covers rent-rate drift for a transaction signed and sent within a few hours. Recompute if it waits longer.

Inclusion fee: 100 is the minimum. On testnet, 95% of recent Soroban transactions paid 100 on 2026-12-25 UTC, and the highest of 809 paid 200. At a busier time 10% paid 200 or more, and 1% paid 40,000 or more [oracle]. You pay at most the base fee the set settles on, so bidding 10,000 or more is reasonable.

### 6.4 Cross-check against simulateTransaction [oracle]

RPC's `minResourceFee` is deliberately higher than our minimum. It adds max(4%, 50,000) instructions, 15% on the refundable part, and max(10%, 500 bytes) on an envelope size estimated with 20 signatures (`sim/simulation.rs:342-352`, `sim/resources.rs:241-306`).

The same rule, computed locally on the same config, matches RPC to the stroop:

| Case | RPC minResourceFee | Computed | Our exact minimum, same config |
|---|---|---|---|
| Upload 100-byte (rate 1000) | 739,363 | 739,363 | 639,124 |
| Upload counter (rate 1000) | 896,130 | 896,130 | 775,459 |
| Create from an existing 5,788-byte testnet wasm (rate 1957) | 32,424 | 32,424 | 24,430 hit, 25,028 miss |
| Read-only invoke of that contract (`decimals`) | 6,309 | 6,309 | 1,487 hit, 1,816 miss |

RPC returned the same footprints and `writeBytes` as section 3 in all four cases, and `diskReadBytes = 0`.

RPC's instruction counts assume a cache hit. For that `decimals` call RPC declared 452,551, while a cache miss needs 1,499,838. A simulated declaration would fail in the ledger where the code was uploaded.

---

## 7. Expiry, archival and restore

- When `liveUntilLedgerSeq < ledgerSeq`:
  - temporary entries behave as if they never existed, and cannot be restored;
  - persistent, instance and code entries are **archived**. They may later be evicted from live state to the hot archive.
- Reading an archived entry without marking it fails with `INVOKE_HOST_FUNCTION_ENTRY_ARCHIVED` (`core/transactions/InvokeHostFunctionOpFrame.cpp:1270-1292`). A contract is unusable if **either** its code or its instance is archived.
- Protocol 30 auto-restores only on request. CAP-66 calls it automatic, but the transaction must declare it:
  1. put the archived key in `readWrite`, even if only read;
  2. set `SorobanTransactionData.ext` to v1 and list the key's `readWrite` index in `archivedSorobanEntries`, strictly ascending, persistent entries only (`TransactionFrame.cpp:920-970`);
  3. add the entry's size to `diskReadBytes` and `writeBytes`;
  4. fund rent as for a brand new entry, with live-until at least `cur + minPersistentTTL - 1` (`InvokeHostFunctionOpFrame.cpp:557-559`; `env/e2e_invoke.rs:327-336`).
- Restored code is a module cache miss in that transaction.
- Marking an entry that turns out to be live is allowed and costs 781 stroops (CAP-66, "Incorrect Entries"). This is a usable hedge near expiry, if you also declare the bytes and rent.
- `RestoreFootprintOp` does the same as a separate transaction.

To detect archival yourself, read the TTL entry: missing or `liveUntilLedgerSeq < next ledger` means archived, if the entry ever existed.

Example, restoring both entries while invoking the constant contract: RW = CODE, INST; `archivedSorobanEntries = [0, 1]`; `diskReadBytes = 304`; `writeBytes = 304`; 219,337 instructions; txSize 348. Minimum **653,115** stroops, nearly the same as uploading again.

---

## 8. Not verified

- The result codes come from reading core. They were not provoked one by one.
- Create and invoke of the two modules in section 6.1 ran only in the local host. RPC checks for those operations used an existing testnet contract.
- State-changing invokes (the counter rows) were not compared with RPC.
- Auto-restore was run in the host with the TTL values core would supply, not against an archived testnet entry. `RestoreFootprintOp` is what `pq renew` uses, and `pq/archival.py` runs it against real Core.
- Instruction bounds hold for the cost tables in section 5.3 and the module shapes tested. Large modules with many functions or types need `parse` and `inst` computed from their own cost inputs.

ConfigSetting entries can be read without RPC, from the archives: `spec/06-ledger-state-from-archives.md`.

## 9. Reproducing

`tests/hostcheck` runs the host that core v30.0.0 embeds, in enforcing mode, and prints instructions, sizes, rent and fees for any contract. Its instruction counts for the modules above are within 0.3% of section 6.2, and its rent is the same.
