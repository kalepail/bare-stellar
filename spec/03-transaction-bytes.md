# 03. Transaction bytes (protocol 30, testnet)

Byte-exact layouts for the smallest signed Stellar transactions, for a C program with no SDK and no generated XDR.

**Status of claims.** Everything here was read from source at the versions below. Statements marked **[ran]** were also executed. Section 10 lists what each oracle covered and what stays unverified. The vectors themselves were never submitted.

| Source | Version | Path prefix used below |
|---|---|---|
| stellar-core | v30.0.0 (0e49751) | `core/` = `reference/stellar-core/src/` |
| XDR | submodule 4f524bb | `xdr/` = `core/protocol-curr/xdr/` |
| xdrpp | a29a170 (core's submodule commit) | `xdrpp/` = `reference/xdrpp/xdrpp/` |
| Soroban host | v30.0.1 (core v30.0.0 embeds 30.0.0) | `env/` = `reference/rs-soroban-env/soroban-env-host/src/` |
| CAPs, SEPs | clone | `caps/` = `reference/stellar-protocol/core/` |
| ed25519-dalek | 2.2.0 (`reference/stellar-core/Cargo.lock:700`) | cargo registry |

Live testnet, read at ledger 6,429,033 (2026-12-25 UTC): protocol 30, core 30.0.0 (0e49751), base fee 100, base reserve 5000000 stroops.

## 0. Sizes at a glance

| Envelope | Bytes | General formula |
|---|---|---|
| (a) CREATE_ACCOUNT | 196 | fixed |
| (b) native PAYMENT | 200 | fixed |
| (c) upload wasm of n bytes | 316 for n = 81 | 232 + pad4(n) |
| (d) CREATE_CONTRACT (V1) | **512** | fixed |
| (d) CREATE_CONTRACT_V2, no constructor args | 520 | 512 + 4 (host fn) + 4 (auth) |
| (e) invoke, zero args | 324 for a 1 to 4 byte name | 320 + pad4(name) |
| (e) invoke, one u32 arg | 332 | above + 8 per u32 arg |

`pad4(n)` = n rounded up to a multiple of 4. All sizes include one signature (76 bytes with its count).

## 1. XDR rules you need

All integers are **big-endian**. Every item is a multiple of 4 bytes.

| Type | Encoding |
|---|---|
| `int32`, `uint32`, enum, bool, union discriminant | 4 bytes |
| `int64`, `uint64` (hyper) | 8 bytes, high word first, only 4-byte aligned |
| `opaque x[N]` | N bytes, then zeros to a multiple of 4. No length. |
| `opaque x<M>`, `string x<M>` | uint32 length, bytes, zeros to a multiple of 4. No NUL. |
| `T x<M>` | uint32 count, then the elements |
| `T* x` | uint32 0 (absent) or 1 followed by T |
| `union` | discriminant, then only the chosen arm; a `void` arm adds nothing |
| `struct` | fields in order, no padding between them |

What core rejects:

| Input | Result | Source |
|---|---|---|
| Non-zero padding byte | throws | `xdrpp/marshal.cc:43-57` |
| Trailing bytes | throws | `xdrpp/marshal.h:207-209`, `299-306` |
| Total length not a multiple of 4 | throws | `xdrpp/marshal.h:158-160` |
| Length or count past the buffer or the type's bound | throws | `xdrpp/marshal.h:185-196`, `xdrpp/types.h:485-545` |
| Optional flag other than 0 or 1 | throws | `xdrpp/types.h:612-613` |
| Unknown enum or union value | throws | `xdrpp/types.h:158-173` |
| Nesting deeper than 1000 | txMALFORMED | `core/transactions/TransactionUtils.cpp:1350-1380` |

- A throw on the overlay **drops the peer**: `core/overlay/TCPPeer.cpp:825-831`. So a badly padded transaction costs you the connection, not just the transaction.
- From protocol 28 core also re-parses the envelope with the Rust `stellar-xdr` decoder: `core/transactions/TransactionUtils.cpp:1350-1380`, `core/rust/src/soroban_proto_any.rs:781-790`. **[ran]** That decoder rejects non-zero padding, trailing bytes, truncation and an optional flag of 2.
- Size limits: classic transactions 100 KiB (`core/overlay/Peer.h:38`); Soroban `tx_max_size_bytes`, live value 132096; overlay message 5 MB from protocol 29 (`core/overlay/Peer.h:26-31`).

## 2. Envelope, hash and signature

```
TransactionEnvelope = int32 2 (ENVELOPE_TYPE_TX) || Transaction || DecoratedSignature<20>
```

Definitions: `xdr/Stellar-transaction.x:939-965` (Transaction), `967-973` (V1 envelope), `1002-1010` (union), `33-37` (DecoratedSignature); `xdr/Stellar-ledger-entries.x:656-669` (EnvelopeType).

**What is hashed** (`core/transactions/TransactionFrame.cpp:154-180`, `xdr/Stellar-transaction.x:1012-1024`):

```
networkID = SHA256("Test SDF Network ; September 2015")      33 ASCII bytes, no NUL
          = cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd472
hash      = SHA256( networkID(32) || int32 2 || Transaction )
signature = Ed25519_sign(seed, hash)                         the message is the 32-byte hash
```

The tagged-union discriminant in the payload is 2, the same as the envelope type. So **the preimage is `networkID || envelope[0 .. S)`**, where S is the offset of the signature count. Nothing needs to be serialised twice.

**Trailer, 76 bytes, at offset S:**

| +off | Size | Field | Value |
|---|---|---|---|
| 0 | 4 | signature count | 1 |
| 4 | 4 | hint | last 4 bytes of the public key (`core/transactions/SignatureUtils.cpp:107-136`) |
| 8 | 4 | signature length | 64. The type is `opaque<64>`, so the length word is present (`xdr/Stellar-types.x:82`). |
| 12 | 64 | signature | R (32) then S (32, little-endian) |

**How many signatures.** Exactly one, from the source account's master key, on a default account. It covers both the transaction-level check (`TransactionFrame.cpp:504-528`) and the operation-level check (`core/transactions/OperationFrame.cpp:217-262`). The maximum is 20.

- **Unused signatures fail the transaction** with txBAD_AUTH_EXTRA: `core/transactions/SignatureChecker.cpp:171-191`, `TransactionFrame.cpp:1571-1575`, `1904-1907`. A duplicate of a valid signature is also unused, because the signer is removed once matched.
- A wrong hint means the key is never tried, giving txBAD_AUTH.
- From protocol 28 a transaction has a budget of 1000 Ed25519 verifications: `SignatureChecker.h:50`, `core/util/ProtocolVersion.h:85`.

**Ed25519 strictness.** Since protocol 25 core verifies with ed25519-dalek `verify_strict`, not libsodium: `core/rust/src/ed25519_verify.rs:17-40`, enabled at `core/ledger/LedgerManagerImpl.cpp:2150-2153`, `core/herder/Upgrades.cpp:1252-1255`, `core/main/ApplicationImpl.cpp:827-833`. In dalek 2.2.0:

| Check | Source |
|---|---|
| Length is exactly 64 | `core/crypto/SecretKey.cpp:447-456` |
| S is canonical, 0 <= S < L | `signature.rs:88-96`; the lax `legacy_compatibility` feature is not enabled in core's manifests |
| Public key decompresses | `verifying.rs:165-173` |
| R decompresses | `verifying.rs:364-367` |
| R and A are not of small order | `verifying.rs:370-372` |
| Recomputed R equals the R bytes (cofactorless, so a non-canonical R fails) | `verifying.rs:374-379` |

**[ran]** Replacing S with S + L makes `verify_strict` fail. A standard RFC 8032 signer passes if it reduces S mod L.

## 3. Envelope tables

Offsets are absolute. "Zero/void?" says whether the field may be zero, or could be replaced by a larger form.

### 3.0 Common header, bytes 0 to 71, identical in every envelope

| Off | Size | Field | Value | Zero/void? |
|---|---|---|---|---|
| 0 | 4 | envelope type | 2 | No. 0 (V0) is rejected, see below. |
| 4 | 4 | sourceAccount type | 0 | Must be 0 for invoke ops; a muxed source is banned there |
| 8 | 32 | source Ed25519 key | | No |
| 40 | 4 | fee, **uint32** | stroops | No. At least 100, plus resourceFee for Soroban |
| 44 | 8 | seqNum, int64 | account seq + 1 | No |
| 52 | 4 | cond | 0 PRECOND_NONE | Yes, void |
| 56 | 4 | memo | 0 MEMO_NONE | Yes; **must** be void for invoke ops |
| 60 | 4 | operation count | 1 | No |
| 64 | 4 | op sourceAccount present | 0 | Yes, absent means the tx source |
| 68 | 4 | operation type | 0, 1 or 24 | CREATE_ACCOUNT is 0 |

Op types: `xdr/Stellar-transaction.x:39-68`. Op struct: `654-719`. Memo `764-785`. Preconditions `832-847`.

This repository's own client (`tx_begin` in `src/tx.c`) sets a last ledger instead: PRECOND_V2 with ledger bounds, which makes every envelope 44 bytes longer than here.

**V0 envelopes do not help.** They would save 4 bytes, but are txNOT_SUPPORTED from protocol 13 (`TransactionFrame.cpp:1256-1264`). Only the HTTP `tx` endpoint converts V0 to V1 (`core/main/CommandHandler.cpp:1069-1080`); nothing on the overlay path calls `convertForV13`. V0 also cannot carry Soroban data.

### 3.1 (a) CREATE_ACCOUNT, 196 bytes, S = 120

Header op type 0, fee 100. Body: `xdr/Stellar-transaction.x:78-82`.

| Off | Size | Field | Value (hex) | Zero/void? |
|---|---|---|---|---|
| 72 | 4 | destination PublicKey type | 00000000 ED25519 |  |
| 76 | 32 | destination ed25519 | 8139770e...8fc9b394 |  |
| 108 | 8 | startingBalance | 0000000000989680 (10000000) | 0 validates; at apply needs 10000000 (1 XLM) unless sponsored |
| 116 | 4 | tx.ext v | 00000000 | Must be 0 |
| 120 | 4 | signatures count | 00000001 |  |
| 124 | 4 | signature hint | b40f6f5c |  |
| 128 | 4 | signature length | 00000040 (64) |  |
| 132 | 64 | signature | dcd89732...f5fdf30a |  |

### 3.2 (b) Native PAYMENT, 200 bytes, S = 124

Header op type 1, fee 100. Body: `xdr/Stellar-transaction.x:92-97`; Asset: `xdr/Stellar-ledger-entries.x:55-67`. The destination is a MuxedAccount, whose type 0 encodes the same as an AccountID.

| Off | Size | Field | Value (hex) | Zero/void? |
|---|---|---|---|---|
| 72 | 4 | destination type | 00000000 KEY_TYPE_ED25519 |  |
| 76 | 32 | destination ed25519 | 8139770e...8fc9b394 |  |
| 108 | 4 | asset type | 00000000 NATIVE | 0 = native, void |
| 112 | 8 | amount | 0000000000000001 | No, must be > 0 |
| 120 | 4 | tx.ext v | 00000000 | Must be 0 |
| 124 | 4 | signatures count | 00000001 |  |
| 128 | 4 | signature hint | b40f6f5c |  |
| 132 | 4 | signature length | 00000040 (64) |  |
| 136 | 64 | signature | 51ba9562...80a1b709 |  |

### 3.3 (c) INVOKE_HOST_FUNCTION, upload wasm, 316 bytes, S = 240

Header op type 24, fee 2000100. HostFunction: `xdr/Stellar-transaction.x:521-531`; op: `623-629`. Every offset after the wasm shifts by pad4(n).

| Off | Size | Field | Value (hex) | Zero/void? |
|---|---|---|---|---|
| 72 | 4 | hostFunction type | 00000002 UPLOAD_CONTRACT_WASM |  |
| 76 | 4 | wasm length | 00000051 (81) | No |
| 80 | 81 | wasm bytes | 0061736d...00000000 |  |
| 161 | 3 | wasm padding | 000000 | Must be zero |
| 164 | 4 | auth count | 00000000 | Yes |
| 168 | 4 | tx.ext v | 00000001 sorobanData | No, must be 1 |
| 172 | 4 | sorobanData.ext v | 00000000 | Yes, void |
| 176 | 4 | footprint.readOnly count | 00000000 | Yes, may be 0 |
| 180 | 4 | footprint.readWrite count | 00000001 | Yes, may be 0 |
| 184 | 4 | readWrite[0] LedgerKey type | 00000007 CONTRACT_CODE |  |
| 188 | 32 | readWrite[0] wasm hash | 8369c12b...dbfdffb8 |  |
| 220 | 4 | resources.instructions | 0016e360 (1500000) | No in practice |
| 224 | 4 | resources.diskReadBytes | 00000000 | Yes |
| 228 | 4 | resources.writeBytes | 000000b8 (184) | Only if readWrite is empty |
| 232 | 8 | resourceFee | 00000000001e8480 (2000000) | No |
| 240 | 4 | signatures count | 00000001 |  |
| 244 | 4 | signature hint | b40f6f5c |  |
| 248 | 4 | signature length | 00000040 (64) |  |
| 252 | 64 | signature | f784249d...d8477503 |  |

### 3.4 (d) INVOKE_HOST_FUNCTION, CREATE_CONTRACT V1, 512 bytes, S = 436

Header op type 24, fee 100100. Args: `xdr/Stellar-transaction.x:501-505`. The code key is read-only and the instance key read-write.

| Off | Size | Field | Value (hex) | Zero/void? |
|---|---|---|---|---|
| 72 | 4 | hostFunction type | 00000001 CREATE_CONTRACT |  |
| 76 | 4 | create ContractIDPreimage type | 00000000 FROM_ADDRESS |  |
| 80 | 4 | create deployer SCAddress type | 00000000 ACCOUNT |  |
| 84 | 4 | create deployer PublicKey type | 00000000 ED25519 |  |
| 88 | 32 | create deployer ed25519 | 8a88e3dd...b40f6f5c |  |
| 120 | 32 | create salt | 03030303...03030303 | Any 32 bytes |
| 152 | 4 | create executable type | 00000000 WASM |  |
| 156 | 32 | create wasm hash | 8369c12b...dbfdffb8 |  |
| 188 | 4 | auth count | 00000001 | No, one entry is required |
| 192 | 4 | auth[0].credentials type | 00000000 SOURCE_ACCOUNT | Yes, void arm |
| 196 | 4 | auth[0].root function type | 00000001 CREATE_CONTRACT_HOST_FN |  |
| 200 | 4 | auth[0] ContractIDPreimage type | 00000000 FROM_ADDRESS |  |
| 204 | 4 | auth[0] deployer SCAddress type | 00000000 ACCOUNT |  |
| 208 | 4 | auth[0] deployer PublicKey type | 00000000 ED25519 |  |
| 212 | 32 | auth[0] deployer ed25519 | 8a88e3dd...b40f6f5c |  |
| 244 | 32 | auth[0] salt | 03030303...03030303 | Must equal the salt above |
| 276 | 4 | auth[0] executable type | 00000000 WASM |  |
| 280 | 32 | auth[0] wasm hash | 8369c12b...dbfdffb8 |  |
| 312 | 4 | auth[0].subInvocations count | 00000000 | Yes, 0 = none |
| 316 | 4 | tx.ext v | 00000001 sorobanData | No, must be 1 |
| 320 | 4 | sorobanData.ext v | 00000000 | Yes, void |
| 324 | 4 | footprint.readOnly count | 00000001 | Yes, may be 0 |
| 328 | 4 | readOnly[0] LedgerKey type | 00000007 CONTRACT_CODE |  |
| 332 | 32 | readOnly[0] wasm hash | 8369c12b...dbfdffb8 |  |
| 364 | 4 | footprint.readWrite count | 00000001 | Yes, may be 0 |
| 368 | 4 | readWrite[0] LedgerKey type | 00000006 CONTRACT_DATA |  |
| 372 | 4 | readWrite[0] SCAddress type | 00000001 CONTRACT |  |
| 376 | 32 | readWrite[0] contract hash | 4153a273...77495b80 |  |
| 408 | 4 | readWrite[0] key SCVal type | 00000014 LEDGER_KEY_CONTRACT_INSTANCE |  |
| 412 | 4 | readWrite[0] durability | 00000001 PERSISTENT |  |
| 416 | 4 | resources.instructions | 000aae60 (700000) | No in practice |
| 420 | 4 | resources.diskReadBytes | 00000000 | Yes |
| 424 | 4 | resources.writeBytes | 00000068 (104) | Only if readWrite is empty |
| 428 | 8 | resourceFee | 00000000000186a0 (100000) | No |
| 436 | 4 | signatures count | 00000001 |  |
| 440 | 4 | signature hint | b40f6f5c |  |
| 444 | 4 | signature length | 00000040 (64) |  |
| 448 | 64 | signature | 89ff4994...7c036e0a |  |

### 3.4b (d) CREATE_CONTRACT_V2, 520 bytes, S = 444

Header as 3.4. Args: `xdr/Stellar-transaction.x:507-513`. It differs from V1 only by the two discriminants and the two extra zero counts.

| Off | Size | Field | Value (hex) | Zero/void? |
|---|---|---|---|---|
| 72 | 4 | hostFunction type | 00000003 CREATE_CONTRACT_V2 |  |
| 76 | 4 | create ContractIDPreimage type | 00000000 FROM_ADDRESS |  |
| 80 | 4 | create deployer SCAddress type | 00000000 ACCOUNT |  |
| 84 | 4 | create deployer PublicKey type | 00000000 ED25519 |  |
| 88 | 32 | create deployer ed25519 | 8a88e3dd...b40f6f5c |  |
| 120 | 32 | create salt | 03030303...03030303 | Any 32 bytes |
| 152 | 4 | create executable type | 00000000 WASM |  |
| 156 | 32 | create wasm hash | 8369c12b...dbfdffb8 |  |
| 188 | 4 | constructorArgs count | 00000000 | Yes, 0 = none |
| 192 | 4 | auth count | 00000001 | No, one entry is required |
| 196 | 4 | auth[0].credentials type | 00000000 SOURCE_ACCOUNT | Yes, void arm |
| 200 | 4 | auth[0].root function type | 00000002 CREATE_CONTRACT_V2_HOST_FN |  |
| 204 | 4 | auth[0] ContractIDPreimage type | 00000000 FROM_ADDRESS |  |
| 208 | 4 | auth[0] deployer SCAddress type | 00000000 ACCOUNT |  |
| 212 | 4 | auth[0] deployer PublicKey type | 00000000 ED25519 |  |
| 216 | 32 | auth[0] deployer ed25519 | 8a88e3dd...b40f6f5c |  |
| 248 | 32 | auth[0] salt | 03030303...03030303 | Must equal the salt above |
| 280 | 4 | auth[0] executable type | 00000000 WASM |  |
| 284 | 32 | auth[0] wasm hash | 8369c12b...dbfdffb8 |  |
| 316 | 4 | auth[0] constructorArgs count | 00000000 | Yes, must match the host fn |
| 320 | 4 | auth[0].subInvocations count | 00000000 | Yes, 0 = none |
| 324 | 4 | tx.ext v | 00000001 sorobanData | No, must be 1 |
| 328 | 4 | sorobanData.ext v | 00000000 | Yes, void |
| 332 | 4 | footprint.readOnly count | 00000001 | Yes, may be 0 |
| 336 | 4 | readOnly[0] LedgerKey type | 00000007 CONTRACT_CODE |  |
| 340 | 32 | readOnly[0] wasm hash | 8369c12b...dbfdffb8 |  |
| 372 | 4 | footprint.readWrite count | 00000001 | Yes, may be 0 |
| 376 | 4 | readWrite[0] LedgerKey type | 00000006 CONTRACT_DATA |  |
| 380 | 4 | readWrite[0] SCAddress type | 00000001 CONTRACT |  |
| 384 | 32 | readWrite[0] contract hash | 4153a273...77495b80 |  |
| 416 | 4 | readWrite[0] key SCVal type | 00000014 LEDGER_KEY_CONTRACT_INSTANCE |  |
| 420 | 4 | readWrite[0] durability | 00000001 PERSISTENT |  |
| 424 | 4 | resources.instructions | 000aae60 (700000) | No in practice |
| 428 | 4 | resources.diskReadBytes | 00000000 | Yes |
| 432 | 4 | resources.writeBytes | 00000068 (104) | Only if readWrite is empty |
| 436 | 8 | resourceFee | 00000000000186a0 (100000) | No |
| 444 | 4 | signatures count | 00000001 |  |
| 448 | 4 | signature hint | b40f6f5c |  |
| 452 | 4 | signature length | 00000040 (64) |  |
| 456 | 64 | signature | 997a8821...27f4dc07 |  |

### 3.5 (e) INVOKE_HOST_FUNCTION, invoke `f()`, 324 bytes, S = 248

Header op type 24, fee 10100. Args: `xdr/Stellar-transaction.x:515-519`. Both keys are read-only. A contract that writes its own instance storage needs the instance key in readWrite.

| Off | Size | Field | Value (hex) | Zero/void? |
|---|---|---|---|---|
| 72 | 4 | hostFunction type | 00000000 INVOKE_CONTRACT |  |
| 76 | 4 | contractAddress SCAddress type | 00000001 CONTRACT |  |
| 80 | 32 | contractAddress contract hash | 4153a273...77495b80 |  |
| 112 | 4 | functionName length | 00000001 | Yes, the empty name works |
| 116 | 1 | functionName bytes | 66 |  |
| 117 | 3 | functionName padding | 000000 | Must be zero |
| 120 | 4 | args count | 00000000 | Yes, 0 = none |
| 124 | 4 | auth count | 00000000 | Yes |
| 128 | 4 | tx.ext v | 00000001 sorobanData | No, must be 1 |
| 132 | 4 | sorobanData.ext v | 00000000 | Yes, void |
| 136 | 4 | footprint.readOnly count | 00000002 | Yes, may be 0 |
| 140 | 4 | readOnly[0] LedgerKey type | 00000006 CONTRACT_DATA |  |
| 144 | 4 | readOnly[0] SCAddress type | 00000001 CONTRACT |  |
| 148 | 32 | readOnly[0] contract hash | 4153a273...77495b80 |  |
| 180 | 4 | readOnly[0] key SCVal type | 00000014 LEDGER_KEY_CONTRACT_INSTANCE |  |
| 184 | 4 | readOnly[0] durability | 00000001 PERSISTENT |  |
| 188 | 4 | readOnly[1] LedgerKey type | 00000007 CONTRACT_CODE |  |
| 192 | 32 | readOnly[1] wasm hash | 8369c12b...dbfdffb8 |  |
| 224 | 4 | footprint.readWrite count | 00000000 | Yes, may be 0 |
| 228 | 4 | resources.instructions | 00061a80 (400000) | No in practice |
| 232 | 4 | resources.diskReadBytes | 00000000 | Yes |
| 236 | 4 | resources.writeBytes | 00000000 | Only if readWrite is empty |
| 240 | 8 | resourceFee | 0000000000002710 (10000) | No |
| 248 | 4 | signatures count | 00000001 |  |
| 252 | 4 | signature hint | b40f6f5c |  |
| 256 | 4 | signature length | 00000040 (64) |  |
| 260 | 64 | signature | 657cb532...d1a47b05 |  |

### 3.5b (e) Invoke `g(7)`, 332 bytes, S = 256

As 3.5, with one SCVal of type 3 (U32) then the value. SCVal: `xdr/Stellar-contract.x:26-81`, `247-309`.

| Off | Size | Field | Value (hex) | Zero/void? |
|---|---|---|---|---|
| 72 | 4 | hostFunction type | 00000000 INVOKE_CONTRACT |  |
| 76 | 4 | contractAddress SCAddress type | 00000001 CONTRACT |  |
| 80 | 32 | contractAddress contract hash | 4153a273...77495b80 |  |
| 112 | 4 | functionName length | 00000001 | Yes, the empty name works |
| 116 | 1 | functionName bytes | 67 |  |
| 117 | 3 | functionName padding | 000000 | Must be zero |
| 120 | 4 | args count | 00000001 | Yes, 0 = none |
| 124 | 4 | args[0] SCVal type | 00000003 U32 |  |
| 128 | 4 | args[0] u32 | 00000007 | Any value |
| 132 | 4 | auth count | 00000000 | Yes |
| 136 | 4 | tx.ext v | 00000001 sorobanData | No, must be 1 |
| 140 | 4 | sorobanData.ext v | 00000000 | Yes, void |
| 144 | 4 | footprint.readOnly count | 00000002 | Yes, may be 0 |
| 148 | 4 | readOnly[0] LedgerKey type | 00000006 CONTRACT_DATA |  |
| 152 | 4 | readOnly[0] SCAddress type | 00000001 CONTRACT |  |
| 156 | 32 | readOnly[0] contract hash | 4153a273...77495b80 |  |
| 188 | 4 | readOnly[0] key SCVal type | 00000014 LEDGER_KEY_CONTRACT_INSTANCE |  |
| 192 | 4 | readOnly[0] durability | 00000001 PERSISTENT |  |
| 196 | 4 | readOnly[1] LedgerKey type | 00000007 CONTRACT_CODE |  |
| 200 | 32 | readOnly[1] wasm hash | 8369c12b...dbfdffb8 |  |
| 232 | 4 | footprint.readWrite count | 00000000 | Yes, may be 0 |
| 236 | 4 | resources.instructions | 00061a80 (400000) | No in practice |
| 240 | 4 | resources.diskReadBytes | 00000000 | Yes |
| 244 | 4 | resources.writeBytes | 00000000 | Only if readWrite is empty |
| 248 | 8 | resourceFee | 0000000000002710 (10000) | No |
| 256 | 4 | signatures count | 00000001 |  |
| 260 | 4 | signature hint | b40f6f5c |  |
| 264 | 4 | signature length | 00000040 (64) |  |
| 268 | 64 | signature | 35023472...90699200 |  |

### 3.6 SorobanTransactionData

`xdr/Stellar-transaction.x:880-900`; resources `858-869`; footprint `850-854`; ext `871-877`.

| Size | Field | Zero/void? |
|---|---|---|
| 4 | (before it) `tx.ext` v | Must be 1 for Soroban, **must be 0 for classic** (`TransactionFrame.cpp:1774-1790`, `1417-1436`) |
| 4 | ext v | Yes. 0 = void. 1 adds `uint32 archivedSorobanEntries<>`, needed only to auto-restore archived RW entries (CAP-66) |
| 4 + keys | footprint.readOnly | Count may be 0 |
| 4 + keys | footprint.readWrite | Count may be 0 |
| 4 | instructions | Validates at 0, but then fails at apply |
| 4 | diskReadBytes | **Yes, 0**. Live Soroban entries are not disk reads since protocol 23 (`core/transactions/InvokeHostFunctionOpFrame.cpp:621-633`). Named `readBytes` before p23, same position |
| 4 | writeBytes | 0 if readWrite is empty; otherwise at least the total XDR size of every readWrite entry that exists afterwards, **changed or not**, without keys or TTL entries (`InvokeHostFunctionOpFrame.cpp:796-815`) |
| 8 | resourceFee, **int64** | Must cover the fee in section 6. `tx.fee` is only uint32 |

Undersized `instructions`, `writeBytes` or rent pass validation, then **fail at apply**. The inclusion fee and non-refundable resource fee are still charged.

`writeBytes` needed: code entry 100 + pad4(n) (184 for n = 81, 140 for n = 40); contract instance with empty storage 104. **[ran]**

### 3.7 LedgerKey layouts

`xdr/Stellar-ledger-entries.x:588-651`, types `92-104`. SCAddress `xdr/Stellar-contract.x:179-215`. Durability `xdr/Stellar-ledger-entries.x:485-488`.

| Key | Bytes | Layout |
|---|---|---|
| Account | 40 | `0`, PublicKey type `0`, key(32) |
| Contract code | 36 | `7`, wasm hash(32) |
| Contract instance | 48 | `6`, SCAddress type `1`, contract ID(32), SCVal type `20` (void), durability `1` |
| Contract data, persistent | 44 + SCVal | `6`, `1`, contract ID(32), SCVal, durability `1` (temporary is `0`) |
| TTL | 36 | `9`, SHA256(XDR of the code or data LedgerKey) |

- The instance key's durability must be 1.
- **A TTL key in a footprint is rejected** (`TransactionFrame.cpp:866-876`). Core handles TTLs itself. TTL keys are only for reading state. Hash rule: `core/ledger/LedgerTypeUtils.cpp:30-38`.
- Only ACCOUNT, TRUSTLINE, CONTRACT_DATA and CONTRACT_CODE keys are allowed. Duplicates within or across the two lists are rejected (`TransactionFrame.cpp:1388-1413`). Sorting is not required (`env/e2e_invoke.rs:1065-1199`).
- The source account's key is not needed in the footprint for any of these.

Vectors (all matched `stellar xdr encode --type LedgerKey`):

```
account                       00000000000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c
contract_code                 000000078369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb8
contract_instance             00000006000000014153a27361055a03b035c7efa0339fb5b700dd98217eb269738b4cb377495b800000001400000001
contract_data_u32_persistent  00000006000000014153a27361055a03b035c7efa0339fb5b700dd98217eb269738b4cb377495b80000000030000000700000001
ttl_of_code                   00000009ec432beff52de9612c89f9583a36864acaa4f224e8e444ccde14cd3b04c6d117
ttl_of_instance               000000093700ffc5b7ea50015d19f33bf3ce8a4fbd2e9f61081442ec5f8049ed649d96e9
```

## 4. Contract ID and authorization

**Contract ID** = SHA256 of a 112-byte HashIDPreimage: `xdr/Stellar-transaction.x:721-762`, `483-499`; `env/host/lifecycle.rs:244-246`.

| Off | Size | Field | Value |
|---|---|---|---|
| 0 | 4 | envelope type | 8 ENVELOPE_TYPE_CONTRACT_ID |
| 4 | 32 | networkID | |
| 36 | 4 | preimage type | 0 FROM_ADDRESS |
| 40 | 4 | SCAddress type | 0 ACCOUNT |
| 44 | 4 | PublicKey type | 0 |
| 48 | 32 | deployer key | |
| 80 | 32 | salt | may be all zeros |

The ID does not depend on the wasm hash or on V1 versus V2. The same deployer and salt give the same ID, and a second create fails. **[ran]**

```
preimage    00000008cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd4720000000000000000000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c0303030303030303030303030303030303030303030303030303030303030303
contract ID 4153a27361055a03b035c7efa0339fb5b700dd98217eb269738b4cb377495b80
```

**Create-contract needs an explicit auth entry even when the deployer is the transaction source.** The host calls `require_auth` on the deployer (`env/host/lifecycle.rs:183-242`) and has no implicit pass for the source account at top level (`env/auth.rs:1198-1210`, `1261-1329`). **[ran]** With an empty auth list the call fails with `Error(Auth, InvalidAction)`, "Unauthorized function call for address".

Source-account credentials are enough when the authorizing address is the transaction source (`env/auth.rs:2417-2430`). They need no nonce, expiry or extra signature, because the envelope signature covers them (`2658-2660`, `2741-2743`).

SorobanAuthorizationEntry for V1 create, 124 bytes (`xdr/Stellar-transaction.x:610-614`, `558-562`, `533-556`):

| +off | Size | Field | Value |
|---|---|---|---|
| 0 | 4 | credentials | 0 SOURCE_ACCOUNT (void) |
| 4 | 4 | function type | 1 CREATE_CONTRACT_HOST_FN (2 for V2) |
| 8 | 76 | ContractIDPreimage | same bytes as in the host function |
| 84 | 36 | executable | 0 WASM, wasm hash(32) |
| 120 | 4 | subInvocations count | 0 |

V2 inserts a 4-byte constructor-args count of 0 at +120, for 128 bytes.

```
auth V1 00000000000000010000000000000000000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c0303030303030303030303030303030303030303030303030303030303030303000000008369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb800000000
auth V2 00000000000000020000000000000000000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c0303030303030303030303030303030303030303030303030303030303030303000000008369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb80000000000000000
```

**V1 or V2?** Both are valid on protocol 30. V1 is 8 bytes smaller. The host turns V1 into V2 with empty args (`env/host/frame.rs:1223-1240`) and maps both auth forms to the same value (`env/auth.rs:803-823`). **[ran]** All four combinations of V1/V2 function with V1/V2 auth succeed. V2 is required only to pass constructor arguments. A wasm without `__constructor` is fine with either (`env/host/lifecycle.rs:101-159`).

An invoke that never reaches `require_auth` uses an auth count of 0. If the contract does call `require_auth` on the source account, add an entry with credentials 0, function type 0 (CONTRACT_FN), then InvokeContractArgs (SCAddress, function name, args) and a subInvocations count.

Function names: at most 32 bytes of `[A-Za-z0-9_]` (`xdr/Stellar-contract.x:11-12`, `reference/rs-soroban-env/soroban-env-common/src/symbol.rs:230-243`), and not starting with `__` (`env/host/frame.rs:39`, `1138-1145`). **[ran]** The empty name is allowed and saves 4 bytes. This repository's wallet and maker export it.

**Wasm needs one custom section.** The host rejects a module without `contractenvmetav0` (`env/vm/parsed_module.rs:458-486`). Its payload is 12 bytes: `int32 0 || uint32 protocol || uint32 prerelease`. The protocol must not exceed the ledger's, and prerelease must be 0. **[ran]** The 40-byte module below, header plus that section only, uploads successfully, for a 272-byte envelope.

```
minimal wasm (40)  0061736d01000000001e11636f6e7472616374656e766d6574617630000000000000001e00000000
vector wasm (81)   0061736d01000000010a026000017e60017e017e030302000107090201660000016700010a0b02040042020b040020000b001e11636f6e7472616374656e766d6574617630000000000000001e00000000
SHA256(vector wasm) 8369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb8
```

The vector wasm exports `f()`, returning void, and `g(x)`, returning x. The wasm hash is SHA256 of the raw bytes, without length or padding.

## 5. Validation checks

In the order core applies them. Source is `core/transactions/TransactionFrame.cpp` unless noted.

| # | Check | Failure | Lines |
|---|---|---|---|
| 1 | XDR round trip and depth | txMALFORMED | 1911-1946 |
| 2 | Soroban: V1 envelope, `tx.ext` v = 1, 0 <= resourceFee <= 2^50 | txMALFORMED | 1774-1790 |
| 3 | Not a V0 envelope | txNOT_SUPPORTED | 1256-1264 |
| 4 | At least one operation | txMISSING_OPERATION | 1296 |
| 5 | A Soroban op must be the only op | txMALFORMED | 1302, 735-753 |
| 6 | Invoke op: MEMO_NONE, no muxed tx or op source (p25+) | txSOROBAN_INVALID | 1315-1328, 341-369 |
| 7 | Resources within network limits, legal footprint keys | txSOROBAN_INVALID | 756-973 |
| 8 | resourceFee <= tx.fee | txSOROBAN_INVALID | 1341-1356 |
| 9 | resourceFee >= fee for the declared resources and size | txSOROBAN_INVALID | 1372-1383 |
| 10 | No duplicate footprint keys | txSOROBAN_INVALID | 1388-1413 |
| 11 | Classic: `tx.ext` v = 0 (p21+) | txMALFORMED | 1417-1436 |
| 12 | Time and ledger bounds, if given | txTOO_EARLY, txTOO_LATE | 1444-1458 |
| 13 | Inclusion fee >= base fee x ops (100). Soroban: tx.fee - resourceFee | txINSUFFICIENT_FEE | 1460, 379-392 |
| 14 | Source account exists | txNO_ACCOUNT | 1473 |
| 15 | No frozen ledger key touched (CAP-77) | txFROZEN_KEY_ACCESSED | 1487 |
| 16 | seqNum = account seqNum + 1 | txBAD_SEQ | 1581-1605 |
| 17 | Signature meets the low threshold | txBAD_AUTH | 1683 |
| 18 | Available balance >= **full** tx.fee | txINSUFFICIENT_BALANCE | 1695-1708 |
| 19 | Operation signature and op-level checks | op result | `OperationFrame.cpp:217-262` |
| 20 | All signatures used | txBAD_AUTH_EXTRA | 1904-1907 |

- **Optional:** time bounds, ledger bounds, minSeqNum, minSeqAge, minSeqLedgerGap, extraSigners, memo, op source. All are void here. A transaction without time bounds stays valid until its sequence number is used, so consider `PRECOND_TIME` (16 more bytes) if a stale resubmission would hurt.
- **Sequence.** A new account starts at `creationLedger << 32` (`core/transactions/TransactionUtils.cpp:1017-1024`), so its first transaction uses `(creationLedger << 32) + 1`. Read the value from the ledger rather than assuming it.
- **Available balance** = balance - (2 + subentries + sponsoring - sponsored) x 5000000 - selling liabilities (`TransactionUtils.cpp:753-779`, `888-913`). An account created with exactly 1 XLM has **zero** available and cannot pay any fee.
- **Mempool:** one pending transaction per source account; a second gets TRY_AGAIN_LATER (`core/herder/TransactionQueue.cpp:343-390`). Create, upload, deploy and invoke must each wait for a ledger, or use different source accounts.
- **CREATE_ACCOUNT:** destination differs from the source and startingBalance >= 0 at validation (`core/transactions/CreateAccountOpFrame.cpp:174-193`). At apply it must be at least 2 x base reserve = 10000000 unless sponsored, and the account must not exist (`82-149`).
- **PAYMENT:** amount > 0 (`core/transactions/PaymentOpFrame.cpp:138-152`); the destination must exist. A native payment to yourself succeeds (`46-64`).
- **Upload:** wasm <= 131072 bytes (`InvokeHostFunctionOpFrame.cpp:1440-1470`). At apply the whole ledger entry, 100 bytes more, has to fit in the same limit, so 130972 is the most (`TransactionUtils.cpp:2012-2027`).

## 6. Soroban fee

Summary only; `spec/04-soroban-resources-and-fees.md` has the full model.

`env/fees.rs:149-205`, `290-416`; `core/transactions/TransactionFrame.cpp:1131-1145`. Every term rounds up. Testnet's rates, which can change by vote, read at ledger 6,428,950 (2026-12-25 UTC):

```
nonrefundable = ceil(instructions*3/10000) + 1250*writeEntries + ceil(writeBytes*437/1024)
              + ceil((txSize+300)*2029/1024) + ceil(txSize*203/1024)
refundable    = rent + ceil((eventBytes + returnValueBytes)*2500/1024)
rent          = sum over new entries of ceil(size*R*ttl / (1024*1215))   (code entries: then ceil(/3))
              + 1250*newEntries + ceil(48*newEntries*437/1024)
```

- `txSize` is the whole envelope **including the signature** (`TransactionFrame.cpp:2637-2641`).
- `ttl` = 120960 ledgers for a new persistent entry. R = rent per KB: **1000**, the lowest it can be, on testnet and mainnet at that time. It follows total ledger state and can change every 64 ledgers, up to 10000 at the target size and far more beyond. On 2026-12-23 testnet's was 1957.
- For code, `size` is the entry plus the compiled module's memory cost: 184 + 20369 = 20553 bytes for the 81-byte wasm.
- Return values count as event bytes (`InvokeHostFunctionOpFrame.cpp:898-899`).

**[ran]** with live cost parameters. Rent at R = 1000:

| Vector | Instructions used | Rent | Needed at declared limits | Lowest possible resourceFee |
|---|---|---|---|---|
| (c) upload, 81 bytes | 988487 | 667341 | 670502 | 670349 |
| (d) create V1 | 413136 | 11383 | 14697 | 14611 |
| (d) create V2 | 413932 | 11383 | 14715 | 14630 |
| (e) invoke `f` | 225770 | 0 | 1432 | 1380 |
| (e) invoke `g(7)` | 226276 | 0 | 1459 | 1407 |

**Rent is over 99% of an upload's fee, and validation does not check it.** An upload with too small a resourceFee is accepted, fails at apply with INSUFFICIENT_REFUNDABLE_FEE, and still pays the inclusion and non-refundable parts. Unused refundable fee is returned, so set resourceFee generously; the only cost is having the balance available.

The committed `reference/stellar-core/soroban-settings/testnet_settings_upgrade.json` does **not** match live testnet: its fee rates are about double and its cost parameters differ. Read the live config instead.

## 7. Strkey (display only)

`base32( version || payload(32) || CRC16 )`: 35 bytes give exactly 56 characters, RFC 4648 alphabet, no padding. `core/crypto/StrKey.cpp:15-34`, `StrKey.h:21-28`, `reference/stellar-protocol/ecosystem/sep-0023.md:41-102`.

| Letter | Version byte | Payload |
|---|---|---|
| G | 0x30 (6 << 3) | Ed25519 public key |
| S | 0x90 (18 << 3) | Ed25519 seed |
| C | 0x10 (2 << 3) | contract ID |
| X | 0xB8 (23 << 3) | a SHA-256 hash. `pq` writes the name of a key this way |

CRC16 is the **XMODEM** variant: polynomial 0x1021, initial value 0, no reflection, no final XOR, check value 0x31C3 for "123456789" (`reference/stellar-core/lib/util/crc16.cpp:32-90`). It covers the version byte and payload, and is appended **low byte first**, unlike everything else here.

```
G  GCFIRY65OQE7DFP5KLNS2PF2LVZMUZYJX4OZIEQ36N2IQANUB5XVYOJR
S  SAAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQCAIBAEAQC5MY
C  CBAVHITTMECVUA5QGXD67IBTT623OAG5TAQX5MTJOOFUZM3XJFNYA72N
```

## 8. What changed from protocol 23 to 30

| Protocol | Change | CAP | Effect here |
|---|---|---|---|
| 23 | `readBytes` became `diskReadBytes`; live Soroban entries are free of disk-read cost; auto-restore via ext v1 | CAP-66 (with CAP-62) | **Cheaper**: diskReadBytes = 0. Same size |
| 23 | New SCAddress types: muxed account, claimable balance, liquidity pool | CAP-67 | None |
| 23 | Parallel Soroban scheduling | CAP-63 | None on bytes |
| 25 | Invoke op: memo and muxed source banned | none found | Must be void |
| 25 | Ed25519 through dalek `verify_strict` | none found | Section 2 |
| 26 | Frozen ledger keys | CAP-77 | New rejection. None are frozen on testnet, four accounts on mainnet (2026-12-25 UTC) |
| 26 | SAC may create G accounts | CAP-73 | None |
| 27 | Credential types 2 and 3; auth payload envelope type 10 | CAP-71, 71-01, 71-02 | None with source-account credentials |
| 28 | External-reference executable | CAP-85 | **Larger**: at least 44 bytes against 36, plus a footprint key |
| 28 | Verification budget of 1000; Rust re-parse at depth 1000 | none found | None for one signature |
| 29 | Overlay message limit cut from 16 MB to 5 MB | none found | None |
| 30 | Muxed contract address, strkey `W` | CAP-84 | None |
| 30 | Millisecond close times | CAP-88 | TimeBounds stay in whole seconds |

**No newer form makes any of these transactions smaller.** The one saving is the protocol 23 drop in read cost. CAPs that only add host functions (68, 69, 74, 75, 78, 79, 80, 82, 86, 87) or change what validators do (65 module cache, 70 timing of consensus, 76 a one-time repair of archived state, 83 dropping a transaction set) do not affect transaction bytes.

The table comes from the CAPs, core's version gates, and a diff of the stellar-xdr 22.1, 27, 28 and 30 definitions. The definitions of 23 to 26 were not compared, so changes inside that span are dated by CAP and by code gate.

## 9. Test vectors

```
seed        0101010101010101010101010101010101010101010101010101010101010101   (32 bytes of 0x01)
public key  8a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c
destination 8139770ea87d175f56a35466c34c7ecccb8d8a91b4ee37a25df60f5b8fc9b394   (seed 32 bytes of 0x02)
salt        0303030303030303030303030303030303030303030303030303030303030303
```

Sequence numbers start at 4294967297, as if the account were created in ledger 1. These are fixed vectors, not submittable transactions.

### (a) CREATE_ACCOUNT, 196 bytes

```
hash      492955e2304295df22d54f48a9fc33f97844255bb8246cdde5753dd89fc2d379
signature dcd8973262e424fafec0766b93b7762e3defece9a1e2298eefbd80995814748b28dc4d7bfd638dd6e4d70cdd8915589d1021da8b915566620e2c662bf5fdf30a
envelope (64 bytes per line)
00000002000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c000000640000000100000001000000000000000000000001
0000000000000000000000008139770ea87d175f56a35466c34c7ecccb8d8a91b4ee37a25df60f5b8fc9b39400000000009896800000000000000001b40f6f5c
00000040dcd8973262e424fafec0766b93b7762e3defece9a1e2298eefbd80995814748b28dc4d7bfd638dd6e4d70cdd8915589d1021da8b915566620e2c662b
f5fdf30a
```

### (b) PAYMENT, 200 bytes

```
hash      35389b78a9d66d32695686dab1d4e6bd6f8aaec7de8a6833e83fcb599b670b7e
signature 51ba95625cbcc963ffcc39a00c2d029c12433d16434a5b97fe10ba01e582e6fa7474d0bb07b83044588ae278192c5d6a7bf33ad1d8860287f41a4ec380a1b709
envelope (64 bytes per line)
00000002000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c000000640000000100000002000000000000000000000001
0000000000000001000000008139770ea87d175f56a35466c34c7ecccb8d8a91b4ee37a25df60f5b8fc9b3940000000000000000000000010000000000000001
b40f6f5c0000004051ba95625cbcc963ffcc39a00c2d029c12433d16434a5b97fe10ba01e582e6fa7474d0bb07b83044588ae278192c5d6a7bf33ad1d8860287
f41a4ec380a1b709
```

### (c) upload wasm, 316 bytes

```
hash      61d00092ea08cf7eee1e20843d17814f8a89227412496f79c7f2e7f13fddaa45
signature f784249db4f7c6beb91ef33e29dd32f73e0ddbc735f6f650607c9d9e2b08a5cce7001a0c9b9b4452c402f2ac8adb270e10377801f9a6c5d385d6cebdd8477503
envelope (64 bytes per line)
00000002000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c001e84e40000000100000003000000000000000000000001
000000000000001800000002000000510061736d01000000010a026000017e60017e017e030302000107090201660000016700010a0b02040042020b04002000
0b001e11636f6e7472616374656e766d6574617630000000000000001e000000000000000000000000000001000000000000000000000001000000078369c12b
5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb80016e36000000000000000b800000000001e848000000001b40f6f5c00000040f784249d
b4f7c6beb91ef33e29dd32f73e0ddbc735f6f650607c9d9e2b08a5cce7001a0c9b9b4452c402f2ac8adb270e10377801f9a6c5d385d6cebdd8477503
```

### (d) CREATE_CONTRACT V1, 512 bytes

```
hash      74dbc7e9da8166a32cb1799d4bcaf5967c909c84093cf7e7ad8e83c1c69434c6
signature 89ff49945113a4cb9ccfec17c8ab2d32e50fd425b45f6e2e89b1a08edafbb792e846815c56c3ee4833663a17a94397e3954adba1bb0462fa3db451667c036e0a
envelope (64 bytes per line)
00000002000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c000187040000000100000004000000000000000000000001
0000000000000018000000010000000000000000000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c0303030303030303
030303030303030303030303030303030303030303030303000000008369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb800000001
00000000000000010000000000000000000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c030303030303030303030303
0303030303030303030303030303030303030303000000008369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb80000000000000001
0000000000000001000000078369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb80000000100000006000000014153a27361055a03
b035c7efa0339fb5b700dd98217eb269738b4cb377495b800000001400000001000aae60000000000000006800000000000186a000000001b40f6f5c00000040
89ff49945113a4cb9ccfec17c8ab2d32e50fd425b45f6e2e89b1a08edafbb792e846815c56c3ee4833663a17a94397e3954adba1bb0462fa3db451667c036e0a
```

### (d) CREATE_CONTRACT_V2, 520 bytes

```
hash      e3018de2b754de0ce6ab3988e91bf88c7cc88f67f6493f8376b8581ab0b34339
signature 997a882118e89c7727a75e23109582b06041bb769a541cf765e2b6697fc567b702d5a3ae07132f5855ff6477d50fa69260dd73d5874e2ce56785c10c27f4dc07
envelope (64 bytes per line)
00000002000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c000187040000000100000004000000000000000000000001
0000000000000018000000030000000000000000000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c0303030303030303
030303030303030303030303030303030303030303030303000000008369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb800000000
0000000100000000000000020000000000000000000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c0303030303030303
030303030303030303030303030303030303030303030303000000008369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb800000000
00000000000000010000000000000001000000078369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb8000000010000000600000001
4153a27361055a03b035c7efa0339fb5b700dd98217eb269738b4cb377495b800000001400000001000aae60000000000000006800000000000186a000000001
b40f6f5c00000040997a882118e89c7727a75e23109582b06041bb769a541cf765e2b6697fc567b702d5a3ae07132f5855ff6477d50fa69260dd73d5874e2ce5
6785c10c27f4dc07
```

### (e) invoke f(), 324 bytes

```
hash      07faf7556b9178ba38d7220cc5e2345eb7b2f426c037f0cd88e772f672cb4452
signature 657cb5328110eb51f70ef243f03a7ff556769c8aadef6adbae2b521a3ca7cae1ca112a73f2c8d6049ab1a07fc578b4e71cf737d9a28010f05cdb584ed1a47b05
envelope (64 bytes per line)
00000002000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c000027740000000100000005000000000000000000000001
000000000000001800000000000000014153a27361055a03b035c7efa0339fb5b700dd98217eb269738b4cb377495b8000000001660000000000000000000000
00000001000000000000000200000006000000014153a27361055a03b035c7efa0339fb5b700dd98217eb269738b4cb377495b80000000140000000100000007
8369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb80000000000061a800000000000000000000000000000271000000001b40f6f5c
00000040657cb5328110eb51f70ef243f03a7ff556769c8aadef6adbae2b521a3ca7cae1ca112a73f2c8d6049ab1a07fc578b4e71cf737d9a28010f05cdb584e
d1a47b05
```

### (e) invoke g(7), 332 bytes

```
hash      d3f35bffe1285e4a3be61c207dadda2db6413794b18dec6dd6b00996f8602fe8
signature 350234724b9c43503aa692ca7a519ffa80ebf86646392f149846fbadbb860c7212703edaa5e3950253b1ef493db3446e9586770328a8a37082b34a8190699200
envelope (64 bytes per line)
00000002000000008a88e3dd7409f195fd52db2d3cba5d72ca6709bf1d94121bf3748801b40f6f5c000027740000000100000006000000000000000000000001
000000000000001800000000000000014153a27361055a03b035c7efa0339fb5b700dd98217eb269738b4cb377495b8000000001670000000000000100000003
000000070000000000000001000000000000000200000006000000014153a27361055a03b035c7efa0339fb5b700dd98217eb269738b4cb377495b8000000014
00000001000000078369c12b5044c230a757faeef8079b8924c82fbd2d0d57d1244fffa0dbfdffb80000000000061a8000000000000000000000000000002710
00000001b40f6f5c00000040350234724b9c43503aa692ca7a519ffa80ebf86646392f149846fbadbb860c7212703edaa5e3950253b1ef493db3446e95867703
28a8a37082b34a8190699200
```

## 10. Verification record

| Check | Covers | Result |
|---|---|---|
| Own generator: pure Python XDR and RFC 8032 Ed25519, with RFC 8032 test 1 as self-check | all 7 | source of the hex |
| `stellar` 30.0.1 `xdr decode` then `encode` (stellar-xdr 30.0.0, same XDR commit as core) | all 7 | identical bytes |
| `stellar tx hash` | all 7 | identical |
| `stellar tx sign` from the unsigned envelope | all 7 | identical bytes |
| Node `crypto`: hash of `networkID || envelope[0..S)`, sign, verify | all 7 | identical |
| ed25519-dalek 2.2.0 `verify_strict` | all 7 | accepted |
| `stellar contract id wasm` | contract ID | identical |
| `stellar strkey decode` | G, S, C | payloads match |
| `stellar xdr encode --type LedgerKey` | 6 keys | identical |
| soroban-env-host 30.0.1, protocol 30, enforcing mode, live cost parameters: upload, create, invoke in sequence | (c), (d) x2, (e) x2 | all succeed within declared limits |

**Not verified**

- Section 5's failure codes and the C++ decoder's behaviour are from reading source. They were not provoked one by one.
- Testnet accepts uploads and creates in these forms, with ledger bounds, and charges what section 6 says (`spec/04` section 6.2).
- (a) and (b) were checked as bytes and signatures only, not applied to a ledger.
- The host run used crate 30.0.1 without a module cache. The host that core embeds (30.0.0, `tests/hostcheck`) needs up to 0.7% more for the same calls, and less than half once the module is in the cache: 110012 for `f`.
- R moves with the ledger's state, and fee rates and limits can change by vote. Re-read them before relying on section 6.
- The mempool may demand more than the minimum inclusion fee under load.
