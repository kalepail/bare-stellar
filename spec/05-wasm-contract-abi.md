# 05. Raw wasm contract ABI, protocol 30

What the protocol 30 host requires of a contract module, what it rejects, and what each choice costs. Enough to emit working contracts as bytes with no soroban-sdk, Rust or spec tooling.

How each statement is backed:

- **[run]**: executed in the p30 host that stellar-core v30.0.0 links, by `tests/hostcheck`.
- **[src]**: read in source, cited as file:line.

Paths are relative to these roots:

| Prefix | Path |
|---|---|
| `host/` | `reference/stellar-core/src/rust/soroban/p30/soroban-env-host/src/` |
| `common/` | `reference/stellar-core/src/rust/soroban/p30/soroban-env-common/src/` |
| `core/` | `reference/stellar-core/src/` |
| `wasmi/` | `src/` of crate `soroban-wasmi 0.31.1-soroban.29.0.0` (the interpreter p30 pins) |

`env.json`, `soroban-env-common` and the host's `vm/` are the same in `rs-soroban-env` v30.0.1.

## 0. Short version

1. A module needs 8 header bytes plus one 32-byte custom section, `contractenvmetav0`. That 40-byte module uploads and deploys. `contractspecv0` is never read.
2. A callable module also needs a type, a function, an export and a body: 66 bytes for `f() -> 0`. Re-exporting an imported host function needs no code at all: 63 bytes.
3. A callable function takes only `i64` parameters and returns exactly one `i64`. Upload does not check this. A wrong signature uploads fine and fails when called.
4. Every argument and result is a tagged 64-bit `Val`. A few host parameters are raw integers instead, including the storage type.
5. Memory, tables, data, globals and a start function are not needed. A start function is rejected.
6. A call costs about 108,000 CPU before your code runs. Each import adds 6,488 per call. A plain wasm instruction costs 4.

## 1. The module

### 1.1 Required pieces, proved by removal [run]

Starting from the 66-byte `const0` (section 6):

| Removed | Fails at | Error |
|---|---|---|
| nothing | | returns `U32(0)` |
| header | upload | (WasmVm, InvalidAction) `magic header not detected` |
| `contractenvmetav0` | upload | (WasmVm, InvalidInput) `contract missing metadata section` |
| type section | upload | (WasmVm, InvalidAction) `unknown type 0` |
| function section | upload | (WasmVm, InvalidAction) `exported function index out of bounds` |
| code section | upload | (WasmVm, InvalidAction) `function and code section have inconsistent lengths` |
| export section | **call** | (WasmVm, MissingValue) `trying to invoke non-existent contract function` |
| everything but header and meta | | uploads and deploys (40 bytes); nothing to call |

### 1.2 `contractenvmetav0`

```
00 1e                                                ; custom section, 30 bytes
11 63 6f 6e 74 72 61 63 74 65 6e 76 6d 65 74 61 76 30  ; "contractenvmetav0"
00 00 00 00                                          ; XDR SCEnvMetaEntry kind 0
00 00 00 1e                                          ; protocol 30, big-endian
00 00 00 00                                          ; pre-release 0
```

Rules (`common/meta.rs:43,60-64`; `host/vm/parsed_module.rs:308-387,442-486`), all [run]:

| Case | Result |
|---|---|
| protocol 0 to 30, pre-release 0 | accepted |
| protocol 31 | (WasmVm, InvalidInput) `contract protocol number is newer than host` |
| protocol 30, pre-release 1 | (WasmVm, InvalidInput) `pre-release number for current protocol does not match host` |
| protocol below 30, pre-release 1 | (WasmVm, InvalidInput) `pre-release number for old protocol is nonzero` |
| empty payload | (WasmVm, InvalidInput) `contract missing environment interface version` |
| payload cut to 11 bytes | (Context, ExceededLimit) `LengthLimitExceeded` |
| entry kind 1 | (Value, InvalidInput) |
| extra bytes after the first entry | ignored |
| two sections of that name | only the first is read |
| section first, last or between others | accepted |

The declared protocol has two effects:

- It gates imports: a host function with minimum protocol N needs both the declared and the ledger protocol to be at least N (`parsed_module.rs:389-440`). Declaring 29 and importing `c.A` fails upload.
- It gates constructors: below 22, `__constructor` is not looked for (`host/host/lifecycle.rs:110`). Declaring 21 also makes `create` cheaper: 128,554 CPU against 185,038 for `const0` [run].

Emit 30 unless you want one of those.

`contractspecv0` does not appear anywhere in the p30 crates or in core's C++ and Rust [src, grep]. Leaving it out costs callers the function names and types that tools read from it.

### 1.3 Rejected at upload

Upload parses, validates, links and instantiates the module once (`lifecycle.rs:316-406`), so link and instantiation errors also surface here. `InvalidAction` below is (WasmVm, InvalidAction). All [run] unless marked.

| Rule | Error |
|---|---|
| Start section | InvalidAction `FoundStartFn` |
| Any `f32`/`f64`, even in an unused type or local | InvalidAction |
| Import of an unknown module or name | InvalidAction `MissingDefinition` |
| Import with the wrong arity or no result | InvalidAction `FuncTypeMismatch` |
| Import of a memory, global or table | InvalidAction `MissingDefinition` |
| Import newer than the declared protocol | InvalidAction `not yet supported by current protocol` |
| Import past its maximum protocol (only `t.0`) | InvalidAction `no longer supported` |
| Exported function with more than 32 parameters | (WasmVm, InvalidInput) `Too many arguments` |
| Duplicate export name, or a name that is not UTF-8 | InvalidAction |
| More than one memory, or more than one table | InvalidAction |
| Initial memory too large for the memory budget | (Budget, ExceededLimit) |
| Table with more than 1,000 entries | (Budget, ExceededLimit) |
| Active data past the end of memory | (WasmVm, IndexBounds) |
| Total data bytes above initial memory, passive data included | (WasmVm, InvalidInput) |
| Total element entries above initial table size, overlaps counted twice | (WasmVm, InvalidInput) |
| Active element past the end of the table | InvalidAction |
| `global.get` in a data offset | InvalidAction |
| Bytes after the last section | InvalidAction |
| Module above the network size limit | rejected by core before the host runs [src] |

Notes:

- **Memory.** The budget is 41,943,040 bytes (640 pages) in core's shipped testnet settings. 639 pages failed upload. 630 pages uploaded, then failed at `create`, which instantiates twice. A declared maximum of 65,536 pages is fine.
- **Size.** `contract_max_size_bytes` is 131,072 in those settings; protocol defaults start at 2,000 (`core/ledger/NetworkConfig.h:38`). Core checks the wasm (`core/transactions/InvokeHostFunctionOpFrame.cpp:1441-1455`) and then the whole ledger entry (`core/transactions/TransactionUtils.cpp:2012-2027`), so the usable maximum is slightly lower. Spec 04 gives 130,972.
- **Parser limits** [src]: function body 128 KiB, 50,000 locals, names 100,000 bytes (`wasmparser-nostd 0.100.2 limits.rs:18-57`).
- **Constant expressions** may use only `i32.const`, `i64.const`, `ref.func`, `ref.null` (`parsed_module.rs:718-740`).

### 1.4 Accepted but useless or risky [run]

- An export name may be empty, contain a dash, or be 1,000 characters long. Only names of 0 to 32 characters from `[A-Za-z0-9_]` can be called, because the name travels as an `SCSymbol`.
- Names starting with `__` cannot be called from outside: (Context, InvalidAction) `can't invoke a reserved function directly` (`host/host/frame.rs:39,1134-1148`).
- Functions that are not exported may have more than 32 parameters.
- Importing the same function twice works, and costs twice.
- `t._` (dummy) is linkable in production. It does nothing.

### 1.5 Constructor

An export named `__constructor` runs once at creation (`lifecycle.rs:22-23,101-159`) [run]:

- It must return Void. Anything else is (Value, UnexpectedType) `constructor returned non-void value`.
- A wrong argument count fails creation.
- With no constructor, passing zero arguments is fine and passing any fails.

### 1.6 Calling a function

The host looks the export up by name and passes one `i64` per argument, with room for one `i64` result (`host/vm.rs:275-391`) [run]:

| Defect | Error at call time |
|---|---|
| No result | (WasmVm, UnexpectedSize) |
| `i32` result | (Value, UnexpectedType) |
| `i32` parameter | (WasmVm, UnexpectedType) |
| Too few or too many arguments | (WasmVm, UnexpectedSize) |
| The export is a global or memory | (WasmVm, UnexpectedType) |

A contract cannot call back into itself through `d._` or `d.0` (`frame.rs:1150-1182`).

## 2. Wasm features and opcodes

Configuration: `host/budget/wasmi_helper.rs:136-159`, with the rest fixed off in `wasmi/engine/config.rs:409-429`.

| On | Off |
|---|---|
| MVP integer instructions, sign extension, mutable globals (also exported), bulk memory, table copy and table init | floats, saturating float conversion, multi-value, reference types, tail calls, extended const, SIMD, threads, multi-memory, exceptions, memory64, component model |

CAP-46-01 (line 158) names only sign extension and mutable globals. The host also enables bulk memory.

**Every opcode the host accepts**, found by trying all 256 one-byte opcodes and `fc 00` to `fc 1f` with several operand stacks [run]:

| Bytes | Instructions |
|---|---|
| `00`-`05` `0b` | unreachable, nop, block, loop, if, else, end |
| `0c`-`11` | br, br_if, br_table, return, call, call_indirect |
| `1a` `1b` | drop, select (untyped) |
| `20`-`24` | local.get/set/tee, global.get/set |
| `28` `29` `2c`-`35` | i32 and i64 loads, all widths |
| `36` `37` `3a`-`3e` | i32 and i64 stores, all widths |
| `3f` `40` | memory.size, memory.grow |
| `41` `42` | i32.const, i64.const |
| `45`-`4f` / `50`-`5a` | i32 / i64 comparisons |
| `67`-`78` / `79`-`8a` | i32 / i64 arithmetic |
| `a7` `ac` `ad` | i32.wrap_i64, i64.extend_i32_s, i64.extend_i32_u |
| `c0`-`c4` | sign extension |
| `fc 08`-`fc 0e` | memory.init, data.drop, memory.copy, memory.fill, table.init, elem.drop, table.copy |

Block types may be empty or a single result. Blocks with parameters are multi-value and rejected.

**`memory.grow` almost never returns -1.** Growing past the declared maximum or the memory budget traps with (Budget, ExceededLimit) (`wasmi_helper.rs:26-83`). It returned -1 only for a request above 65,536 pages [run].

**Stack** [src]: 1,024 call frames and 131,072 value slots (`wasmi/engine/stack/mod.rs:23-29`). Infinite recursion gives (Budget, ExceededLimit) [run].

## 3. Val encoding

A `Val` is 64 bits: tag in bits 0-7, body in bits 8-63. Some types split the body into **minor** (bits 8-31) and **major** (bits 32-63). Source: `common/val.rs:21-40,49-163,666-703`.

```
63                              32 31                    8 7        0
[            major              ][         minor         ][   tag   ]
[                        body (56 bits)                  ][   tag   ]
```

### 3.1 Tags

| Tag | Type | Body |
|---|---|---|
| 0 | False | 0 |
| 1 | True | 0 |
| 2 | Void | 0 |
| 3 | Error | major = code, minor = type |
| 4 | U32 | major = value, minor = 0 |
| 5 | I32 | major = value (two's complement), minor = 0 |
| 6 / 7 | U64 / I64 small | 56-bit unsigned / signed |
| 8 / 9 | Timepoint / Duration small | 56-bit unsigned |
| 10 / 11 | U128 / I128 small | 56-bit unsigned / signed |
| 12 / 13 | U256 / I256 small | 56-bit unsigned / signed |
| 14 | Symbol small | up to 9 characters, 6 bits each |
| 64 / 65 | U64 / I64 object | major = handle, minor = 0 |
| 66 / 67 | Timepoint / Duration object | same |
| 68 / 69 | U128 / I128 object | same |
| 70 / 71 | U256 / I256 object | same |
| 72 / 73 / 74 | Bytes / String / Symbol object | same |
| 75 / 76 | Vec / Map object | same |
| 77 / 78 | Address / MuxedAddress object | same |
| 79 | ExecutableTag object | same |

Every other tag is invalid. So is a nonzero body on 0-2, or a nonzero minor on 4, 5 and objects [run].

### 3.2 Making and reading words

| Value | Word | Reading it back |
|---|---|---|
| Bool | `0` or `1` | `i32.wrap_i64` gives a wasm condition |
| Void | `2` | |
| U32 n | `n << 32 \| 4` | `x >> 32` (unsigned) |
| I32 n | `(n & 0xffffffff) << 32 \| 5` | `x >> 32` (signed) |
| unsigned small v, v < 2^56 | `v << 8 \| tag` | `x >> 8` (unsigned) |
| signed small v, -2^55 <= v < 2^55 | `v << 8 \| tag` | `x >> 8` (signed) |
| Contract error c | `c << 32 \| 3` | |

Examples [run]: U32 42 = `0x2a_00000004`. I32 -1 = `0xffffffff_00000005`. U64 5 = `0x506`. I128 -5 = `0xfffffffffffffb0b`.

### 3.3 Small and object forms

- The host always delivers an argument in small form when it fits in 56 bits, and as an object otherwise. `u64: 2^56-1` arrives with tag 6, `2^56` with tag 64. `i64: -2^55` arrives with tag 7, one less with tag 65 [run].
- **So every 64-bit and 128-bit parameter needs both paths.** `i.0` and its siblings accept only the object form; given a small value they trap with (Value, InvalidInput) [run].
- Host functions typed `U64Val`, `U256Val` or `I256Val` accept both.
- The two forms are the same value to the host: same storage key, equal under `x.0`, same result to the caller [run]. They are different words, so `i64.eq` is not value equality.

### 3.4 Small symbols

Codes (`common/symbol.rs:97-105,237-264`): `_` = 1, `0`-`9` = 2-11, `A`-`Z` = 12-37, `a`-`z` = 38-63. Code 0 means absent.

```
body = 0
for each character: body = body << 6 | code      ; last character ends in the lowest bits
word = body << 8 | 14
```

| Symbol | Word [run] |
|---|---|
| (empty) | `0x0e` |
| `a` | `0x260e` |
| `ab` | `0x9a70e` |
| `count` | `0x28d3acf90e` |
| `transfer` | `0xe779b3e2bab70e` |
| `Zz_09azAZ` | `0x25fc108b9bf3250e` |

Nine characters use 54 bits; the top two body bits must be 0. Ten to 32 characters need a Symbol object, built from memory with `b.j`. A zero code inside a word is skipped, not rejected: `a`,0,`b` reads back as `ab` [run]. Never emit one.

### 3.5 Objects

The word holds a handle, not data: `index << 1` in the major half, numbered from 0 within the call (`host/host_object.rs:321-454`). A made-up handle or a changed tag traps with (Value, InvalidInput) [run]. Handles mean nothing outside the current call. Store the Val through the host, never the raw word.

### 3.6 Errors, returns and traps

Error types: Contract 0, WasmVm 1, Context 2, Storage 3, Object 4, Crypto 5, Events 6, Budget 7, Value 8, Auth 9.
Error codes, for types other than Contract: ArithDomain 0, IndexBounds 1, InvalidInput 2, MissingValue 3, ExistingValue 4, ExceededLimit 5, InvalidAction 6, InternalError 7, UnexpectedType 8, UnexpectedSize 9. Contract errors carry any u32.

A function may return any valid Val. **Returning an Error is a failure, not a value** (`frame.rs:517-571`) [run]:

| Function does | Caller sees |
|---|---|
| returns Error(Contract, n) | Error(Contract, n), all changes rolled back |
| returns any other Error | (Context, InvalidAction) |
| returns an invalid word, such as an untagged integer | (Value, UnexpectedType) |
| calls `x.5` with a contract error | Error(Contract, n) |
| `unreachable` | (WasmVm, InvalidAction) |
| divides by zero, or overflows signed division | (WasmVm, ArithDomain) |
| loads or stores out of bounds | (WasmVm, IndexBounds) |
| `call_indirect` on a null slot / wrong type | (WasmVm, MissingValue) / (WasmVm, UnexpectedType) |
| exhausts CPU, memory or stack | (Budget, ExceededLimit) |
| has a host call fail | that call's error; the contract cannot catch it |

Only `d.0` (try_call) catches a failure. The caller gets an Error Val: the contract error code if there was one, otherwise (Context, InvalidAction), whatever the real cause [run]. Budget exhaustion is not catchable (`env.json`, `try_call`).

## 4. Host functions

All 202 imports, generated from `env.json`. In wasm every parameter and the result is `i64`.

- **`°` marks a raw integer, not a Val.** Everything else is a tagged word.
- **Min** is the lowest protocol for both the ledger and the module's declared protocol. Blank means no minimum.
- A wrong tag, or an out-of-range enum, traps with (Value, InvalidInput) (`host/vm/dispatch.rs:26-34`) [run].

What a small language needs:

| Purpose | Imports |
|---|---|
| Storage | `l._` put, `l.0` has, `l.1` get, `l.2` del |
| TTL | `l.7` data entry, `l.8` own instance and code |
| Auth | `a.0` require_auth, `a._` with chosen arguments, `a.3` authorise a deeper call |
| Events | `x.1`, with `v._` and `v.6` to build topics |
| Fail with a code | return the Error word, or `x.5` |
| Ledger and self | `x.3` sequence, `x.4` timestamp, `x.7` own address |
| Cross-contract | `d._` call, `d.0` try_call |
| 64/128-bit objects | `i._`-`i.2` (64-bit), `i.3`-`i.5` (u128), `i.6`-`i.8` (i128) |
| 256-bit arithmetic | `i.n`-`i.C`; `i.H`-`i.O` return Void on overflow instead of trapping |
| Linear memory | `v.g` `v.h` vec, `m.9` `m.a` map, `b.1`-`b.3` bytes, `b.i` string, `b.j` symbol. All need a memory exported as `memory` |
| Crypto | `c._` sha256, `c.1` keccak256, `c.0` ed25519, `c.3` secp256r1, `c.2` secp256k1, `c.A`-`c.C` ML-DSA |
| Compare any two Vals | `x.0`, returns raw -1, 0 or 1 |

| Import | Long name | Arguments | Returns | Min |
|---|---|---|---|---|
| **`x`** | **context** (10) | | | |
| `x._` | log_from_linear_memory | msg_pos: U32Val, msg_len: U32Val, vals_pos: U32Val, vals_len: U32Val | Void |  |
| `x.0` | obj_cmp | a: Val, b: Val | i64° |  |
| `x.1` | contract_event | topics: VecObject, data: Val | Void |  |
| `x.2` | get_ledger_version |  | U32Val |  |
| `x.3` | get_ledger_sequence |  | U32Val |  |
| `x.4` | get_ledger_timestamp |  | U64Val |  |
| `x.5` | fail_with_error | error: Error | Void |  |
| `x.6` | get_ledger_network_id |  | BytesObject |  |
| `x.7` | get_current_contract_address |  | AddressObject |  |
| `x.8` | get_max_live_until_ledger |  | U32Val |  |
| **`i`** | **int** (52) | | | |
| `i._` | obj_from_u64 | v: u64° | U64Object |  |
| `i.0` | obj_to_u64 | obj: U64Object | u64° |  |
| `i.1` | obj_from_i64 | v: i64° | I64Object |  |
| `i.2` | obj_to_i64 | obj: I64Object | i64° |  |
| `i.3` | obj_from_u128_pieces | hi: u64°, lo: u64° | U128Object |  |
| `i.4` | obj_to_u128_lo64 | obj: U128Object | u64° |  |
| `i.5` | obj_to_u128_hi64 | obj: U128Object | u64° |  |
| `i.6` | obj_from_i128_pieces | hi: i64°, lo: u64° | I128Object |  |
| `i.7` | obj_to_i128_lo64 | obj: I128Object | u64° |  |
| `i.8` | obj_to_i128_hi64 | obj: I128Object | i64° |  |
| `i.9` | obj_from_u256_pieces | hi_hi: u64°, hi_lo: u64°, lo_hi: u64°, lo_lo: u64° | U256Object |  |
| `i.a` | u256_val_from_be_bytes | bytes: BytesObject | U256Val |  |
| `i.b` | u256_val_to_be_bytes | val: U256Val | BytesObject |  |
| `i.c` | obj_to_u256_hi_hi | obj: U256Object | u64° |  |
| `i.d` | obj_to_u256_hi_lo | obj: U256Object | u64° |  |
| `i.e` | obj_to_u256_lo_hi | obj: U256Object | u64° |  |
| `i.f` | obj_to_u256_lo_lo | obj: U256Object | u64° |  |
| `i.g` | obj_from_i256_pieces | hi_hi: i64°, hi_lo: u64°, lo_hi: u64°, lo_lo: u64° | I256Object |  |
| `i.h` | i256_val_from_be_bytes | bytes: BytesObject | I256Val |  |
| `i.i` | i256_val_to_be_bytes | val: I256Val | BytesObject |  |
| `i.j` | obj_to_i256_hi_hi | obj: I256Object | i64° |  |
| `i.k` | obj_to_i256_hi_lo | obj: I256Object | u64° |  |
| `i.l` | obj_to_i256_lo_hi | obj: I256Object | u64° |  |
| `i.m` | obj_to_i256_lo_lo | obj: I256Object | u64° |  |
| `i.n` | u256_add | lhs: U256Val, rhs: U256Val | U256Val |  |
| `i.o` | u256_sub | lhs: U256Val, rhs: U256Val | U256Val |  |
| `i.p` | u256_mul | lhs: U256Val, rhs: U256Val | U256Val |  |
| `i.q` | u256_div | lhs: U256Val, rhs: U256Val | U256Val |  |
| `i.r` | u256_rem_euclid | lhs: U256Val, rhs: U256Val | U256Val |  |
| `i.s` | u256_pow | lhs: U256Val, rhs: U32Val | U256Val |  |
| `i.t` | u256_shl | lhs: U256Val, rhs: U32Val | U256Val |  |
| `i.u` | u256_shr | lhs: U256Val, rhs: U32Val | U256Val |  |
| `i.v` | i256_add | lhs: I256Val, rhs: I256Val | I256Val |  |
| `i.w` | i256_sub | lhs: I256Val, rhs: I256Val | I256Val |  |
| `i.x` | i256_mul | lhs: I256Val, rhs: I256Val | I256Val |  |
| `i.y` | i256_div | lhs: I256Val, rhs: I256Val | I256Val |  |
| `i.z` | i256_rem_euclid | lhs: I256Val, rhs: I256Val | I256Val |  |
| `i.A` | i256_pow | lhs: I256Val, rhs: U32Val | I256Val |  |
| `i.B` | i256_shl | lhs: I256Val, rhs: U32Val | I256Val |  |
| `i.C` | i256_shr | lhs: I256Val, rhs: U32Val | I256Val |  |
| `i.D` | timepoint_obj_from_u64 | v: u64° | TimepointObject |  |
| `i.E` | timepoint_obj_to_u64 | obj: TimepointObject | u64° |  |
| `i.F` | duration_obj_from_u64 | v: u64° | DurationObject |  |
| `i.G` | duration_obj_to_u64 | obj: DurationObject | u64° |  |
| `i.H` | u256_checked_add | lhs: U256Val, rhs: U256Val | Val | 26 |
| `i.I` | u256_checked_sub | lhs: U256Val, rhs: U256Val | Val | 26 |
| `i.J` | u256_checked_mul | lhs: U256Val, rhs: U256Val | Val | 26 |
| `i.K` | u256_checked_pow | lhs: U256Val, rhs: U32Val | Val | 26 |
| `i.L` | i256_checked_add | lhs: I256Val, rhs: I256Val | Val | 26 |
| `i.M` | i256_checked_sub | lhs: I256Val, rhs: I256Val | Val | 26 |
| `i.N` | i256_checked_mul | lhs: I256Val, rhs: I256Val | Val | 26 |
| `i.O` | i256_checked_pow | lhs: I256Val, rhs: U32Val | Val | 26 |
| **`m`** | **map** (14) | | | |
| `m._` | map_new |  | MapObject |  |
| `m.0` | map_put | m: MapObject, k: Val, v: Val | MapObject |  |
| `m.1` | map_get | m: MapObject, k: Val | Val |  |
| `m.2` | map_del | m: MapObject, k: Val | MapObject |  |
| `m.3` | map_len | m: MapObject | U32Val |  |
| `m.4` | map_has | m: MapObject, k: Val | Bool |  |
| `m.5` | map_key_by_pos | m: MapObject, i: U32Val | Val |  |
| `m.6` | map_val_by_pos | m: MapObject, i: U32Val | Val |  |
| `m.7` | map_keys | m: MapObject | VecObject |  |
| `m.8` | map_values | m: MapObject | VecObject |  |
| `m.9` | map_new_from_linear_memory | keys_pos: U32Val, vals_pos: U32Val, len: U32Val | MapObject |  |
| `m.a` | map_unpack_to_linear_memory | map: MapObject, keys_pos: U32Val, vals_pos: U32Val, len: U32Val | Void |  |
| `m.b` | sparse_map_new_from_linear_memory | keys_pos: U32Val, vals_pos: U32Val, len: U32Val | MapObject | 28 |
| `m.c` | sparse_map_unpack_to_linear_memory | map: MapObject, keys_pos: U32Val, vals_pos: U32Val, len: U32Val | Void | 28 |
| **`v`** | **vec** (19) | | | |
| `v._` | vec_new |  | VecObject |  |
| `v.0` | vec_put | v: VecObject, i: U32Val, x: Val | VecObject |  |
| `v.1` | vec_get | v: VecObject, i: U32Val | Val |  |
| `v.2` | vec_del | v: VecObject, i: U32Val | VecObject |  |
| `v.3` | vec_len | v: VecObject | U32Val |  |
| `v.4` | vec_push_front | v: VecObject, x: Val | VecObject |  |
| `v.5` | vec_pop_front | v: VecObject | VecObject |  |
| `v.6` | vec_push_back | v: VecObject, x: Val | VecObject |  |
| `v.7` | vec_pop_back | v: VecObject | VecObject |  |
| `v.8` | vec_front | v: VecObject | Val |  |
| `v.9` | vec_back | v: VecObject | Val |  |
| `v.a` | vec_insert | v: VecObject, i: U32Val, x: Val | VecObject |  |
| `v.b` | vec_append | v1: VecObject, v2: VecObject | VecObject |  |
| `v.c` | vec_slice | v: VecObject, start: U32Val, end: U32Val | VecObject |  |
| `v.d` | vec_first_index_of | v: VecObject, x: Val | Val |  |
| `v.e` | vec_last_index_of | v: VecObject, x: Val | Val |  |
| `v.f` | vec_binary_search | v: VecObject, x: Val | u64° |  |
| `v.g` | vec_new_from_linear_memory | vals_pos: U32Val, len: U32Val | VecObject |  |
| `v.h` | vec_unpack_to_linear_memory | vec: VecObject, vals_pos: U32Val, len: U32Val | Void |  |
| **`l`** | **ledger** (21) | | | |
| `l._` | put_contract_data | k: Val, v: Val, t: StorageType° | Void |  |
| `l.0` | has_contract_data | k: Val, t: StorageType° | Bool |  |
| `l.1` | get_contract_data | k: Val, t: StorageType° | Val |  |
| `l.2` | del_contract_data | k: Val, t: StorageType° | Void |  |
| `l.3` | create_contract | deployer: AddressObject, wasm_hash: BytesObject, salt: BytesObject | AddressObject |  |
| `l.4` | create_asset_contract | serialized_asset: BytesObject | AddressObject |  |
| `l.5` | upload_wasm | wasm: BytesObject | BytesObject |  |
| `l.6` | update_current_contract_wasm | hash: BytesObject | Void |  |
| `l.7` | extend_contract_data_ttl | k: Val, t: StorageType°, threshold: U32Val, extend_to: U32Val | Void |  |
| `l.8` | extend_current_contract_instance_and_code_ttl | threshold: U32Val, extend_to: U32Val | Void |  |
| `l.9` | extend_contract_instance_and_code_ttl | contract: AddressObject, threshold: U32Val, extend_to: U32Val | Void |  |
| `l.a` | get_contract_id | deployer: AddressObject, salt: BytesObject | AddressObject |  |
| `l.b` | get_asset_contract_id | serialized_asset: BytesObject | AddressObject |  |
| `l.c` | extend_contract_instance_ttl | contract: AddressObject, threshold: U32Val, extend_to: U32Val | Void | 21 |
| `l.d` | extend_contract_code_ttl | contract: AddressObject, threshold: U32Val, extend_to: U32Val | Void | 21 |
| `l.e` | create_contract_with_constructor | deployer: AddressObject, wasm_hash: BytesObject, salt: BytesObject, constructor_args: VecObject | AddressObject | 22 |
| `l.f` | extend_contract_data_ttl_v2 | k: Val, t: StorageType°, extend_to: U32Val, min_extension: U32Val, max_extension: U32Val | Void | 26 |
| `l.g` | extend_contract_instance_and_code_ttl_v2 | contract: AddressObject, extension_scope: ContractTtlExtension°, extend_to: U32Val, min_extension: U32Val, max_extension: U32Val | Void | 26 |
| `l.h` | create_executable_tag | tag_string: StringObject | ExecutableTagObject | 28 |
| `l.i` | create_external_ref_contract | deployer: AddressObject, executable_owner: AddressObject, tag: ExecutableTagObject, salt: BytesObject, constructor_args: VecObject | AddressObject | 28 |
| `l.j` | update_current_contract_executable_ref | executable_owner: AddressObject, tag: ExecutableTagObject | Void | 28 |
| **`d`** | **call** (2) | | | |
| `d._` | call | contract: AddressObject, func: Symbol, args: VecObject | Val |  |
| `d.0` | try_call | contract: AddressObject, func: Symbol, args: VecObject | Val |  |
| **`b`** | **buf** (26) | | | |
| `b._` | serialize_to_bytes | v: Val | BytesObject |  |
| `b.0` | deserialize_from_bytes | b: BytesObject | Val |  |
| `b.1` | bytes_copy_to_linear_memory | b: BytesObject, b_pos: U32Val, lm_pos: U32Val, len: U32Val | Void |  |
| `b.2` | bytes_copy_from_linear_memory | b: BytesObject, b_pos: U32Val, lm_pos: U32Val, len: U32Val | BytesObject |  |
| `b.3` | bytes_new_from_linear_memory | lm_pos: U32Val, len: U32Val | BytesObject |  |
| `b.4` | bytes_new |  | BytesObject |  |
| `b.5` | bytes_put | b: BytesObject, i: U32Val, u: U32Val | BytesObject |  |
| `b.6` | bytes_get | b: BytesObject, i: U32Val | U32Val |  |
| `b.7` | bytes_del | b: BytesObject, i: U32Val | BytesObject |  |
| `b.8` | bytes_len | b: BytesObject | U32Val |  |
| `b.9` | bytes_push | b: BytesObject, u: U32Val | BytesObject |  |
| `b.a` | bytes_pop | b: BytesObject | BytesObject |  |
| `b.b` | bytes_front | b: BytesObject | U32Val |  |
| `b.c` | bytes_back | b: BytesObject | U32Val |  |
| `b.d` | bytes_insert | b: BytesObject, i: U32Val, u: U32Val | BytesObject |  |
| `b.e` | bytes_append | b1: BytesObject, b2: BytesObject | BytesObject |  |
| `b.f` | bytes_slice | b: BytesObject, start: U32Val, end: U32Val | BytesObject |  |
| `b.g` | string_copy_to_linear_memory | s: StringObject, s_pos: U32Val, lm_pos: U32Val, len: U32Val | Void |  |
| `b.h` | symbol_copy_to_linear_memory | s: SymbolObject, s_pos: U32Val, lm_pos: U32Val, len: U32Val | Void |  |
| `b.i` | string_new_from_linear_memory | lm_pos: U32Val, len: U32Val | StringObject |  |
| `b.j` | symbol_new_from_linear_memory | lm_pos: U32Val, len: U32Val | SymbolObject |  |
| `b.k` | string_len | s: StringObject | U32Val |  |
| `b.l` | symbol_len | s: SymbolObject | U32Val |  |
| `b.m` | symbol_index_in_linear_memory | sym: Symbol, slices_pos: U32Val, len: U32Val | U32Val |  |
| `b.n` | string_to_bytes | str: StringObject | BytesObject | 23 |
| `b.o` | bytes_to_string | bytes: BytesObject | StringObject | 23 |
| **`c`** | **crypto** (40) | | | |
| `c._` | compute_hash_sha256 | x: BytesObject | BytesObject |  |
| `c.0` | verify_sig_ed25519 | k: BytesObject, x: BytesObject, s: BytesObject | Void |  |
| `c.1` | compute_hash_keccak256 | x: BytesObject | BytesObject |  |
| `c.2` | recover_key_ecdsa_secp256k1 | msg_digest: BytesObject, signature: BytesObject, recovery_id: U32Val | BytesObject |  |
| `c.3` | verify_sig_ecdsa_secp256r1 | public_key: BytesObject, msg_digest: BytesObject, signature: BytesObject | Void | 21 |
| `c.4` | bls12_381_check_g1_is_in_subgroup | point: BytesObject | Bool | 22 |
| `c.5` | bls12_381_g1_add | point1: BytesObject, point2: BytesObject | BytesObject | 22 |
| `c.6` | bls12_381_g1_mul | point: BytesObject, scalar: U256Val | BytesObject | 22 |
| `c.7` | bls12_381_g1_msm | vp: VecObject, vs: VecObject | BytesObject | 22 |
| `c.8` | bls12_381_map_fp_to_g1 | fp: BytesObject | BytesObject | 22 |
| `c.9` | bls12_381_hash_to_g1 | msg: BytesObject, dst: BytesObject | BytesObject | 22 |
| `c.a` | bls12_381_check_g2_is_in_subgroup | point: BytesObject | Bool | 22 |
| `c.b` | bls12_381_g2_add | point1: BytesObject, point2: BytesObject | BytesObject | 22 |
| `c.c` | bls12_381_g2_mul | point: BytesObject, scalar: U256Val | BytesObject | 22 |
| `c.d` | bls12_381_g2_msm | vp: VecObject, vs: VecObject | BytesObject | 22 |
| `c.e` | bls12_381_map_fp2_to_g2 | fp2: BytesObject | BytesObject | 22 |
| `c.f` | bls12_381_hash_to_g2 | msg: BytesObject, dst: BytesObject | BytesObject | 22 |
| `c.g` | bls12_381_multi_pairing_check | vp1: VecObject, vp2: VecObject | Bool | 22 |
| `c.h` | bls12_381_fr_add | lhs: U256Val, rhs: U256Val | U256Val | 22 |
| `c.i` | bls12_381_fr_sub | lhs: U256Val, rhs: U256Val | U256Val | 22 |
| `c.j` | bls12_381_fr_mul | lhs: U256Val, rhs: U256Val | U256Val | 22 |
| `c.k` | bls12_381_fr_pow | lhs: U256Val, rhs: U64Val | U256Val | 22 |
| `c.l` | bls12_381_fr_inv | lhs: U256Val | U256Val | 22 |
| `c.m` | bn254_g1_add | point1: BytesObject, point2: BytesObject | BytesObject | 25 |
| `c.n` | bn254_g1_mul | point: BytesObject, scalar: U256Val | BytesObject | 25 |
| `c.o` | bn254_multi_pairing_check | vp1: VecObject, vp2: VecObject | Bool | 25 |
| `c.p` | poseidon_permutation | input: VecObject, field: Symbol, t: U32Val, d: U32Val, rounds_f: U32Val, rounds_p: U32Val, mds: VecObject, round_constants: VecObject | VecObject | 25 |
| `c.q` | poseidon2_permutation | input: VecObject, field: Symbol, t: U32Val, d: U32Val, rounds_f: U32Val, rounds_p: U32Val, mat_internal_diag_m_1: VecObject, round_constants: VecObject | VecObject | 25 |
| `c.r` | bn254_g1_msm | vp: VecObject, vs: VecObject | BytesObject | 26 |
| `c.s` | bn254_fr_add | lhs: U256Val, rhs: U256Val | U256Val | 26 |
| `c.t` | bn254_fr_sub | lhs: U256Val, rhs: U256Val | U256Val | 26 |
| `c.u` | bn254_fr_mul | lhs: U256Val, rhs: U256Val | U256Val | 26 |
| `c.v` | bn254_fr_pow | lhs: U256Val, rhs: U64Val | U256Val | 26 |
| `c.w` | bn254_fr_inv | lhs: U256Val | U256Val | 26 |
| `c.x` | bls12_381_g1_is_on_curve | point: BytesObject | Bool | 26 |
| `c.y` | bls12_381_g2_is_on_curve | point: BytesObject | Bool | 26 |
| `c.z` | bn254_g1_is_on_curve | point: BytesObject | Bool | 26 |
| `c.A` | verify_sig_ml_dsa_44 | public_key: BytesObject, msg: BytesObject, signature: BytesObject, context: BytesObject | Void | 30 |
| `c.B` | verify_sig_ml_dsa_65 | public_key: BytesObject, msg: BytesObject, signature: BytesObject, context: BytesObject | Void | 30 |
| `c.C` | verify_sig_ml_dsa_87 | public_key: BytesObject, msg: BytesObject, signature: BytesObject, context: BytesObject | Void | 30 |
| **`a`** | **address** (12) | | | |
| `a._` | require_auth_for_args | address: AddressObject, args: VecObject | Void |  |
| `a.0` | require_auth | address: AddressObject | Void |  |
| `a.1` | strkey_to_address | strkey: Val | AddressObject |  |
| `a.2` | address_to_strkey | address: AddressObject | StringObject |  |
| `a.3` | authorize_as_curr_contract | auth_entires: VecObject | Void |  |
| `a.4` | get_address_from_muxed_address | muxed_address: MuxedAddressObject | AddressObject | 23 |
| `a.5` | get_id_from_muxed_address | muxed_address: MuxedAddressObject | U64Val | 23 |
| `a.6` | get_address_executable | address: AddressObject | Val | 23 |
| `a.7` | strkey_to_muxed_address | strkey: Val | Val | 26 |
| `a.8` | muxed_address_to_strkey | address: Val | StringObject | 26 |
| `a.9` | get_delegated_signers_for_current_auth_check |  | VecObject | 27 |
| `a.a` | delegate_account_auth | address: AddressObject | Void | 27 |
| **`t`** | **test** (2) | | | |
| `t._` | dummy0 |  | Val |  |
| `t.0` | protocol_gated_dummy |  | Val | 19, max 19 |
| **`p`** | **prng** (4) | | | |
| `p._` | prng_reseed | seed: BytesObject | Void |  |
| `p.0` | prng_bytes_new | length: U32Val | BytesObject |  |
| `p.1` | prng_u64_in_inclusive_range | lo: u64°, hi: u64° | u64° |  |
| `p.2` | prng_vec_shuffle | vec: VecObject | VecObject |  |

## 5. Storage, TTL and auth

`42 xx` is `i64.const`. The storage type is a **raw** constant (`common/storage_type.rs:11-17`): `42 00` temporary, `42 01` persistent, `42 02` instance. Passing `U32(1)` instead traps with (Value, InvalidInput) [run].

```
<key> <value> 42 01  call l._   1a          put          -> Void
<key>         42 01  call l.0   a7          has          -> i32 condition
<key>         42 01  call l.1               get          -> Val, traps if missing
<key>         42 01  call l.2   1a          delete       -> Void, also if missing
<key> 42 01 <U32 threshold> <U32 extend_to>  call l.7  1a     extend one entry
      <U32 threshold> <U32 extend_to>        call l.8  1a     extend own instance and code
<address>            call a.0   1a          require_auth -> Void, traps if refused
```

Behaviour [run] unless marked:

- **Get on a missing key traps** with (Storage, MissingValue) in all three types. Use `has` first.
- **Any Val works as a key or value,** including Void and Error. A stored contract error comes back as an ordinary Val.
- **Footprint.** Persistent and temporary entries have their own key. Instance storage lives inside the instance entry, so writing it moves that entry to read-write, and every call loads all of it.
- **New entries** live for the network minimum: 120,960 ledgers persistent and 720 temporary in core's shipped testnet settings. The entry is live through `current + minimum - 1`.
- **`l.7` and `l.8`** extend when remaining TTL is less than **or equal to** the threshold (`host/storage.rs:619`). `env.json` says "below". `threshold > extend_to` traps.
- **Past the network maximum,** persistent entries are clamped and temporary entries trap with (Storage, InvalidAction) (`storage.rs:535-547`).
- `l.7` on a missing key traps. `l.7` with instance storage traps; use `l.8`.
- **`require_auth` covers the current function with all its arguments,** exactly as the caller sent them.
- **Call `require_auth` once per address per call.** The second one failed with (Auth, InvalidAction) even though the authorisation was valid, and simulation refuses it with (Auth, ExistingValue) (`host/auth.rs:1954-1991,2036-2043`).
- `require_auth` on a contract address makes the host call that contract's `__check_auth`, unless that contract is the direct caller. So a contract without `__check_auth` can send the XLM it holds. Both [run].

**Do not pass a caller's Val through as a storage type.** False, True and Void are the words 0, 1 and 2, the same as temporary, persistent and instance. An unchecked parameter would let the caller pick the storage type.

## 6. Hand-assembled contracts

The bytes below are the exact contents of `tests/hostcheck/probes/contracts/*.wasm`. Everything after `;` is comment. To rebuild one: `sed 's/;.*//' file.hex | xxd -r -p > file.wasm`.

### 6.1 Results [run]

CPU / memory from the enforcing entry point core uses. "Miss" means the module was uploaded in the same ledger, so it is not in the module cache.

| Module | Bytes | Upload | Create | Invoke | Invoke, miss |
|---|---|---|---|---|---|
| `empty` | 40 | 955,180 / 347,523 | 180,270 / 159,160 | | |
| `ledger_seq` | 63 | 974,044 / 349,969 | 197,890 / 160,930 | 114,557 / 80,000 | |
| `const0` | 66 | 976,485 / 350,172 | 185,038 / 159,558 | 107,849 / 79,316 | 207,595 / 99,498 |
| `const42` | 71 | 980,491 / 350,626 | 185,038 / 159,562 | 107,849 / 79,320 | |
| `add1` | 81 | 988,644 / 351,559 | 185,042 / 159,574 | 108,178 / 79,404 | 210,459 / 100,154 |
| `add1_checked` | 91 | 996,658 / 352,468 | 185,044 / 159,582 | 108,196 / 79,412 | |
| `counter_u64`, first call | 134 | 1,031,510 / 356,675 | 223,972 / 164,442 | 149,151 / 88,265 | 287,871 / 113,176 |
| `counter_u64`, later calls | | | | 155,994 / 89,105 | 294,714 / 114,016 |
| `counter_u32`, first call | 137 | 1,033,970 / 356,957 | 223,974 / 164,446 | 149,151 / 88,245 | |
| `counter_u32`, later calls | | | | 155,857 / 89,069 | |

Footprints:

| Step | Read-only | Read-write |
|---|---|---|
| Upload | | ContractCode(sha256 of wasm) |
| Create | ContractCode | ContractData(contract, LedgerKeyContractInstance, Persistent) |
| Invoke `const*`, `add1*`, `ledger_seq` | instance, ContractCode | |
| Invoke `counter_*` | instance, ContractCode | ContractData(contract, U32(0), Persistent) |

These are the smallest I found, not proven minimums. An empty export name saves one more byte in each callable module and still works (62, 65, 80, 133 and 136 bytes were run); the name to call is then `""`.

### 6.2 `empty`, 40 bytes

```
; file: empty
; Smallest module the host will store. Exports nothing, so nothing is callable.
00 61 73 6d                   ; "\0asm"
01 00 00 00                   ; wasm version 1
00 1e                         ; custom section, 30 bytes
  11                          ;   name length 17
  63 6f 6e 74 72 61 63 74 65 6e 76 6d 65 74 61 76 30   ; "contractenvmetav0"
  00 00 00 00                 ;   XDR SCEnvMetaEntry kind 0 (interface version)
  00 00 00 1e                 ;   protocol 30
  00 00 00 00                 ;   pre-release 0
```

### 6.3 `ledger_seq`, 63 bytes

```
; file: ledger_seq
; Smallest callable module: exports the host function x.3 (ledger sequence)
; directly. No function or code section. f() -> u32
00 61 73 6d 01 00 00 00       ; "\0asm", version 1
01 05                         ; type section, 5 bytes
  01                          ;   1 type
  60 00 01 7e                 ;   type 0: func, 0 params, 1 result, i64
02 07                         ; import section, 7 bytes
  01                          ;   1 import
  01 78                       ;   module "x"
  01 33                       ;   name "3" = get_ledger_sequence
  00 00                       ;   kind func, type 0      -> func 0
07 05                         ; export section, 5 bytes
  01                          ;   1 export
  01 66                       ;   name "f"
  00 00                       ;   kind func, index 0 (the import itself)
00 1e                         ; custom section, 30 bytes
  11                          ;   name length 17
  63 6f 6e 74 72 61 63 74 65 6e 76 6d 65 74 61 76 30   ; "contractenvmetav0"
  00 00 00 00                 ;   XDR SCEnvMetaEntry kind 0 (interface version)
  00 00 00 1e                 ;   protocol 30
  00 00 00 00                 ;   pre-release 0
```

### 6.4 (a) `const0`, 66 bytes, and `const42`, 71 bytes

```
; file: const0
; f() -> u32 : returns 0
00 61 73 6d 01 00 00 00       ; "\0asm", version 1
01 05                         ; type section, 5 bytes
  01                          ;   1 type
  60 00 01 7e                 ;   type 0: func, 0 params, 1 result, i64
03 02                         ; function section, 2 bytes
  01 00                       ;   1 function, of type 0   -> func 0
07 05                         ; export section, 5 bytes
  01                          ;   1 export
  01 66                       ;   name "f"
  00 00                       ;   kind func, index 0
0a 06                         ; code section, 6 bytes
  01                          ;   1 body
  04                          ;   body is 4 bytes
  00                          ;   no local declarations
  42 04                       ;   i64.const 4 = U32(0): value 0 << 32 | tag 4
  0b                          ;   end
00 1e                         ; custom section, 30 bytes
  11                          ;   name length 17
  63 6f 6e 74 72 61 63 74 65 6e 76 6d 65 74 61 76 30   ; "contractenvmetav0"
  00 00 00 00                 ;   XDR SCEnvMetaEntry kind 0 (interface version)
  00 00 00 1e                 ;   protocol 30
  00 00 00 00                 ;   pre-release 0
```

```
; file: const42
; f() -> u32 : returns 42
00 61 73 6d 01 00 00 00       ; "\0asm", version 1
01 05 01 60 00 01 7e          ; type 0: () -> i64
03 02 01 00                   ; func 0: type 0
07 05 01 01 66 00 00          ; export "f" = func 0
0a 0b                         ; code section, 11 bytes
  01                          ;   1 body
  09                          ;   body is 9 bytes
  00                          ;   no local declarations
  42 84 80 80 80 a0 05        ;   i64.const 0x2a_00000004 = 42 << 32 | 4 (signed LEB128)
  0b                          ;   end
00 1e                         ; custom section, 30 bytes
  11                          ;   name length 17
  63 6f 6e 74 72 61 63 74 65 6e 76 6d 65 74 61 76 30   ; "contractenvmetav0"
  00 00 00 00                 ;   XDR SCEnvMetaEntry kind 0 (interface version)
  00 00 00 1e                 ;   protocol 30
  00 00 00 00                 ;   pre-release 0
```

### 6.5 (b) `add1`, 81 bytes, and `add1_checked`, 91 bytes

The type check is a division: `1 / (tag is U32)` is 1 for a U32 and traps with (WasmVm, ArithDomain) for anything else. I32, Bool and U64 arguments were all refused [run].

```
; file: add1
; f(x: u32) -> u32 : x + 1, traps unless x is a U32Val. Wraps at u32::MAX.
; word = x + ((1 / (low32(x) == 4)) << 32); a wrong type divides by zero.
00 61 73 6d 01 00 00 00       ; "\0asm", version 1
01 06                         ; type section, 6 bytes
  01                          ;   1 type
  60 01 7e 01 7e              ;   type 0: (i64) -> i64
03 02 01 00                   ; func 0: type 0
07 05 01 01 66 00 00          ; export "f" = func 0
0a 14                         ; code section, 20 bytes
  01                          ;   1 body
  12                          ;   body is 18 bytes
  00                          ;   no local declarations
  20 00                       ;   local.get 0            x
  42 01                       ;   i64.const 1            x 1
  20 00                       ;   local.get 0            x 1 x
  a7                          ;   i32.wrap_i64           x 1 low32(x)
  41 04                       ;   i32.const 4            the U32 tag, minor bits zero
  46                          ;   i32.eq                 x 1 (0 or 1)
  ad                          ;   i64.extend_i32_u
  80                          ;   i64.div_u              x 1, or trap
  42 20                       ;   i64.const 32
  86                          ;   i64.shl                x (1 << 32)
  7c                          ;   i64.add                the U32 body is the high half
  0b                          ;   end
00 1e                         ; custom section, 30 bytes
  11                          ;   name length 17
  63 6f 6e 74 72 61 63 74 65 6e 76 6d 65 74 61 76 30   ; "contractenvmetav0"
  00 00 00 00                 ;   XDR SCEnvMetaEntry kind 0 (interface version)
  00 00 00 1e                 ;   protocol 30
  00 00 00 00                 ;   pre-release 0
```

```
; file: add1_checked
; f(x: u32) -> u32 : x + 1, traps unless x is a U32Val below u32::MAX.
00 61 73 6d 01 00 00 00       ; "\0asm", version 1
01 06 01 60 01 7e 01 7e       ; type 0: (i64) -> i64
03 02 01 00                   ; func 0: type 0
07 05 01 01 66 00 00          ; export "f" = func 0
0a 1e                         ; code section, 30 bytes
  01 1c 00                    ;   1 body, 28 bytes, no locals
  20 00                       ;   local.get 0
  42 01                       ;   i64.const 1
  20 00 a7 41 04 46           ;   low32(x) == 4
  20 00                       ;   local.get 0
  42 84 80 80 80 70           ;   i64.const 0xffffffff_00000004 = U32(u32::MAX)
  52                          ;   i64.ne
  71                          ;   i32.and
  ad 80                       ;   i64.extend_i32_u, i64.div_u : trap unless both hold
  42 20 86 7c                 ;   << 32, add
  0b                          ;   end
00 1e                         ; custom section, 30 bytes
  11                          ;   name length 17
  63 6f 6e 74 72 61 63 74 65 6e 76 6d 65 74 61 76 30   ; "contractenvmetav0"
  00 00 00 00                 ;   XDR SCEnvMetaEntry kind 0 (interface version)
  00 00 00 1e                 ;   protocol 30
  00 00 00 00                 ;   pre-release 0
```

### 6.6 (c) `counter_u64`, 134 bytes, and `counter_u32`, 137 bytes

The u64 version is smaller because adding one to a small U64 is `+ 0x100` (3 bytes to load), while a U32 needs `+ 0x1_00000000` (6 bytes). Changing the three storage-type bytes from `01` to `00` or `02` gives a temporary or an instance counter of the same size.

```
; file: counter_u64
; f() -> u64 : adds one to a Persistent counter and returns the new value.
; Key is U32(0). Goes back to 0 after 2^56 - 1, the highest small U64.
00 61 73 6d 01 00 00 00       ; "\0asm", version 1
01 12                         ; type section, 18 bytes
  03                          ;   3 types
  60 02 7e 7e 01 7e           ;   type 0: (i64, i64) -> i64          has, get
  60 03 7e 7e 7e 01 7e        ;   type 1: (i64, i64, i64) -> i64     put
  60 00 01 7e                 ;   type 2: () -> i64                  f
02 13                         ; import section, 19 bytes
  03                          ;   3 imports
  01 6c 01 30 00 00           ;   "l" "0" func type 0  has_contract_data  -> func 0
  01 6c 01 31 00 00           ;   "l" "1" func type 0  get_contract_data  -> func 1
  01 6c 01 5f 00 01           ;   "l" "_" func type 1  put_contract_data  -> func 2
03 02 01 02                   ; func 3: type 2
07 05 01 01 66 00 03          ; export "f" = func 3
0a 28                         ; code section
  01 26                       ;   1 body, its size
  01 01 7e                    ;   1 local group: 1 x i64             local 0 = new value
  42 04                       ;   i64.const U32(0)                   key, for put
  42 04                       ;   i64.const U32(0)                   key
  42 01                       ;   i64.const 1                        raw StorageType::Persistent
  10 00                       ;   call has                           True = 1, False = 0
  a7                          ;   i32.wrap_i64                       a Bool Val is its own condition
  04 7e                       ;   if (result i64)
    42 04 42 01 10 01         ;     get(key, Persistent)
  05                          ;   else
    42 06                     ;     u64 zero as a Val
  0b                          ;   end
  42 80 02   ;   i64.const one, in the body of the Val
  7c                          ;   i64.add
  22 00                       ;   local.tee 0
  42 01                       ;   i64.const 1                        raw StorageType::Persistent
  10 02                       ;   call put                           (key, value, type) -> Void
  1a                          ;   drop
  20 00                       ;   local.get 0
  0b                          ;   end
00 1e                         ; custom section, 30 bytes
  11                          ;   name length 17
  63 6f 6e 74 72 61 63 74 65 6e 76 6d 65 74 61 76 30   ; "contractenvmetav0"
  00 00 00 00                 ;   XDR SCEnvMetaEntry kind 0 (interface version)
  00 00 00 1e                 ;   protocol 30
  00 00 00 00                 ;   pre-release 0
```

```
; file: counter_u32
; f() -> u32 : adds one to a Persistent counter and returns the new value.
; Key is U32(0). Wraps at the maximum of u32.
00 61 73 6d 01 00 00 00       ; "\0asm", version 1
01 12                         ; type section, 18 bytes
  03                          ;   3 types
  60 02 7e 7e 01 7e           ;   type 0: (i64, i64) -> i64          has, get
  60 03 7e 7e 7e 01 7e        ;   type 1: (i64, i64, i64) -> i64     put
  60 00 01 7e                 ;   type 2: () -> i64                  f
02 13                         ; import section, 19 bytes
  03                          ;   3 imports
  01 6c 01 30 00 00           ;   "l" "0" func type 0  has_contract_data  -> func 0
  01 6c 01 31 00 00           ;   "l" "1" func type 0  get_contract_data  -> func 1
  01 6c 01 5f 00 01           ;   "l" "_" func type 1  put_contract_data  -> func 2
03 02 01 02                   ; func 3: type 2
07 05 01 01 66 00 03          ; export "f" = func 3
0a 2b                         ; code section
  01 29                       ;   1 body, its size
  01 01 7e                    ;   1 local group: 1 x i64             local 0 = new value
  42 04                       ;   i64.const U32(0)                   key, for put
  42 04                       ;   i64.const U32(0)                   key
  42 01                       ;   i64.const 1                        raw StorageType::Persistent
  10 00                       ;   call has                           True = 1, False = 0
  a7                          ;   i32.wrap_i64                       a Bool Val is its own condition
  04 7e                       ;   if (result i64)
    42 04 42 01 10 01         ;     get(key, Persistent)
  05                          ;   else
    42 04                     ;     u32 zero as a Val
  0b                          ;   end
  42 80 80 80 80 10   ;   i64.const one, in the body of the Val
  7c                          ;   i64.add
  22 00                       ;   local.tee 0
  42 01                       ;   i64.const 1                        raw StorageType::Persistent
  10 02                       ;   call put                           (key, value, type) -> Void
  1a                          ;   drop
  20 00                       ;   local.get 0
  0b                          ;   end
00 1e                         ; custom section, 30 bytes
  11                          ;   name length 17
  63 6f 6e 74 72 61 63 74 65 6e 76 6d 65 74 61 76 30   ; "contractenvmetav0"
  00 00 00 00                 ;   XDR SCEnvMetaEntry kind 0 (interface version)
  00 00 00 1e                 ;   protocol 30
  00 00 00 00                 ;   pre-release 0
```

## 7. What a small compiler needs

### 7.1 Where the cost goes

`const0` costs 107,849 CPU to invoke. Running its code accounts for 12 of that [run]:

| Item | CPU |
|---|---|
| Fixed instantiation charge | 43,030 |
| SHA-256 (IDs and keys) | 26,158 |
| Memory allocation and copying | 20,055 |
| Decoding inputs | 11,424 |
| One export | 2,321 |
| Encoding outputs | 2,001 |
| Entering the function | 1,945 |
| Comparisons | 662 |
| One function, one custom section | 241 |
| Wasm instructions | 12 |

**Added per invocation by module shape** [run]:

| Addition | CPU | Memory bytes |
|---|---|---|
| Import, the same one twice counts twice | +6,488 | +810 |
| Exported function | +2,382 | +194 |
| Internal function | +59 | +118 |
| Global | +85 | +61 |
| Unused type | 0 | +4 |
| Memory, 1 page | +8,626 | +62,990 |
| Memory, 16 pages | +131,506 | +1,046,030 |
| Table with 1 element | +360 | +130 |
| 1,000-byte custom section | +539 | +3,002 |

A 1,000-byte custom section also adds 812,334 CPU to the upload.

**Instructions**: 1 fuel is 4 CPU (`wasmi_helper.rs:126-134`; measured over 200 copies) [run].

| Instruction | CPU |
|---|---|
| const, local, arithmetic (division too), compare, drop, select, store | 4 |
| load, if | 8 |
| global.get/set, memory.size | 12 |
| call to an internal function and back | 276, plus its body |
| nop, block, end | 0 |

**Host calls**: marginal CPU, with arguments and drop included [run].

| Call | First | Repeat |
|---|---|---|
| Cheapest call (`t._`, `x.3`, `x.4`) | 567 | 567 |
| `x.7` own address | 1,550 | 1,550 |
| `l.0` has, persistent or temporary | 15,213 | 1,665 |
| `l.1` get, entry already touched | 1,665 | 1,665 |
| `l._` put, persistent or temporary | 20,140 | 4,826 |
| `l.0` has, instance | 664 | 622 |
| `l._` put, instance | 9,227 | 1,246 |
| `l.7` / `l.8` extend TTL | 2,975 / 4,814 | 1,982 / 3,208 |
| `a.0` require_auth, transaction source | 10,514 | fails |
| `v._` new vec / plus one `v.6` push | 1,504 / 3,653 | same |
| `v.g` vec of 1 / of 4 from memory | 2,124 / 2,139 | same |
| `x.1` event, one topic, vec building included | 9,777 | 9,777 |
| `i._` make a u64 object | 1,512 | 1,512 |
| `i.n` / `i.p` 256-bit add / multiply | 4,753 / 6,348 | same |
| `b.3` + `c._` SHA-256 of 32 bytes | 9,538 | 9,538 |
| `d._` call to another contract | 115,795 | 115,803 |

The `d._` figure is for a callee with 5 imports and 12 exports. Signature checks are the expensive end. On testnet, before hashing the message: Ed25519 706,689, ML-DSA-65 2,536,581 and secp256r1 3,000,906 CPU (`tests/hostcheck/src/cost_params.rs`).

### 7.2 Must provide

1. The meta section, and one all-`i64`, single-result wrapper for each public function.
2. **A tag check on every argument.** The host checks only that a word is some valid Val, not that it is the type you expect.
3. Boxing and unboxing for u32, i32, bool, void and small symbols, done with inline constants and shifts.
4. Both small and object paths for u64, i64, u128 and i128, or a documented 56-bit limit that traps on object tags.
5. Overflow checks. Wasm arithmetic wraps, and adding to a tagged word can wrap silently: `add1` turns `u32::MAX` into 0 [run].
6. `if`, loops, locals, internal calls and `unreachable`.
7. Contract errors as return words.
8. Raw constants for storage types, kept as a separate type in the compiler so they never mix with Vals.

### 7.3 Can omit

Memory, data segments, an allocator, tables, globals, a start function, floats, `contractspecv0`, and symbols over 9 characters. Vecs, maps and strings can stay as opaque host handles.

### 7.4 Code generation rules that follow from the costs

1. **Emit an import only if it is used,** and once per module. Every call to any function pays for all of them. One import costs as much as 1,600 wasm instructions.
2. **Do arithmetic inline.** The cheapest host call equals 140 instructions.
3. **Do not add a memory until something needs it.** For one or two pushes, `v._` and `v.6` cost less CPU than a memory page plus `v.g`. From three pushes on, memory wins on CPU but uses about 62,000 more bytes of the memory budget [run].
4. **If you need memory, ask for 1 page.** Sixteen pages cost more than the rest of the call.
5. **Do not optimise `has` then `get`.** The second touch costs 1,665.
6. **Inline tiny helpers.** A call costs 69 instructions.
7. **Optimise bytes, not instructions.** Upload cost and rent follow size; running simple code is almost free.
8. **Expect about twice the CPU in the ledger where the module was uploaded** (the "miss" column).

### 7.5 Prior art

Sorolang (`reference/sorolang/src/backend.rs:1377-1418`) emits modules directly. It adds a memory, a mutable arena global and data only when needed, and always writes both custom sections.

## 8. Checks and gaps

**Harness.** `tests/hostcheck` links core's p30 host source, discovers the footprint by simulation, then runs the enforcing `e2e_invoke::invoke_host_function` with a module cache and prints that run's numbers. `tests/hostcheck/probes/run.sh` prints the findings marked [run] here.

```
cd tests/hostcheck && cargo build --release
target/release/hostcheck probes/contracts/add1.wasm f 41
target/release/hostcheck probes/contracts/counter_u32.wasm f -- f -- f     # same ledger state
target/release/hostcheck module.wasm --uncached --costs --diag f sym:abc i128:-5
```

Exit status is 0 on success, 1 if the host refused something, 2 for a harness problem.

**Cost parameters.** Every CPU and memory number here is for the 95 pairs of values that testnet's ledger held on 2026-12-23. **Validators vote on them, so read them again before relying on a number**: `gen_cost_params.py` does. Files in a repository go out of date: nine CPU prices are higher than in core's `soroban-settings/testnet_settings_upgrade.json`, among them Ed25519 with 706,689 instead of 377,551. A private network starts with the values core installs, which differ again: the fixed part of decoding an entry costs 59,052 there and 331 on testnet.

**Not verified:**

- Core's own size checks were read, not run.
- Live pubnet cost parameters and limits.
- Stack depth and wasm parser limits, beyond infinite recursion.
- Crypto functions other than SHA-256, Ed25519 and ML-DSA-65. `c.A` was only linked.
- `a.3`.
- How explorers, CLIs and SDKs behave when `contractspecv0` is missing.
