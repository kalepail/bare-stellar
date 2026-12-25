# 06. Ledger state and results from a history archive

How to read testnet accounts, contract data, network settings and transaction results from static files over plain HTTP, and how to prove them. No RPC, Horizon or local stellar-core.

**Who uses it.** `lookup` in `wallet/worker.js` finds what a contract has of a token this way (2.6 to 2.8), and whether an address is a token that `pq` can send. It checks every bucket file against its name, but takes the list of files from the archive without proof (3.5, steps 1 to 6), and does not look at the TTL. `src/` reads no bucket files.

**Sources.** Citations are `path:line` relative to `reference/stellar-core/src`, tag v30.0.0 (0e49751a). `ledger.x`, `entries.x`, `scp.x`, `tx.x` and `config.x` mean `protocol-curr/xdr/Stellar-{ledger,ledger-entries,SCP,transaction,contract-config-setting}.x`. The archive is written by stellar-core 30.1.0, whose source was not available.

**Evidence tags.** A tag covers the sentence or line it ends. On a lead-in line it covers the list, table or code block below. Sections 8 and 9 have one tag for the whole section.

| Tag | Meaning |
|---|---|
| [run] | Computed or measured on testnet data, 2026-12-23 and 24, with scripts that are not in this repository. Unless another ledger is named: checkpoint 6402623, protocol 30 |
| [src] | Read in stellar-core v30.0.0 |
| [src][run] | Read in source and confirmed on live data |
| [not checked] | Inferred, or known to be untested. Collected in section 10 |

**Where to look first.**

| Question | Section |
|---|---|
| From an agreed header hash to the bucket list hash and the bucket files | 3.5, layouts in 2.2 and 3.1 |
| Record framing for one account or contract-data entry, live and hot archive | 2.6 |
| Which level wins | 2.8 |
| Download size and time for one key | 4.2 |

---

## 0. Short version

1. Every 64 ledgers the archive publishes the full state as up to 42 content-addressed gzip files, plus headers, transactions, results and SCP messages. [src][run] It appears about 11 s after the checkpoint ledger closes. [run]
2. Every byte can be checked by SHA-256 up to a ledger header. **The checkpoint's own SCP signatures do not cover that header's state.** The header is proven by the *next* ledger's transaction set. [src][run]
3. A bucket's hash covers the whole file. **Stopping early, or fetching a byte range, gives unverified data.** [src]
4. Verified lookup of one key: 3.4 MB in 1.4 s if it changed in the last checkpoint, 1.31 GB in 18.9 s if it is old or does not exist. [run]
5. So do not look up what can be derived. A new account's sequence is `createdLedger << 32`. [src][run] Settings can be pinned at build time and watched through headers, about 4 MB a day. [src][run]
6. A transaction with `minSeqNum = 0` needs no knowledge of the current sequence number. [src][run]
7. Results are cheap: about 185 KB per checkpoint, proven against `txSetResultHash`. [run]

---

## 1. Archive layout

### 1.1 Hosts and HTTP

Three archives, one per SDF testnet validator (`docs/stellar-core_testnet.cfg:18,25,32`, relative to the stellar-core root): [src][run]

```
http://history.stellar.org/prd/core-testnet/core_testnet_001/
http://history.stellar.org/prd/core-testnet/core_testnet_002/
http://history.stellar.org/prd/core-testnet/core_testnet_003/
```

They share one host, so they are not independent sources. All three listed the same buckets. [run]

HTTP behaviour: [run]

| Fact | Detail |
|---|---|
| Port 80 | Answers directly, no redirect to HTTPS |
| `.xdr.gz` files | `Content-Length`, `Accept-Ranges: bytes`, type `binary/octet-stream`, **no `Content-Encoding`**: the body is the gzip file |
| JSON | Chunked with no length on HTTP/1.1. An HTTP/1.0 request gets it unchunked, ended by close |
| Missing file | 404. A checkpoint not yet published is a 404 |
| Range | Works, 206 |
| User-Agent | None, empty, or `curl` is fine. **`Python-urllib/3.9` gets 403** |
| Stalls | 5 parallel downloads hung for over 2 minutes with the connection open and no error. Use a read timeout and resume with `Range` |

### 1.2 Checkpoints

- Frequency is 64 ledgers (`history/HistoryManagerImpl.cpp:146-157`). [src][run]
- The checkpoint containing ledger `L` is `((L / 64) + 1) * 64 - 1`, the same as `L | 63` (`history/HistoryManager.h:226-233`). [src][run]
- It covers `C-63 .. C`. The first covers 1..63, because there is no ledger 0 (`history/HistoryManager.h:256-266`). [src]
- Files are named after the last ledger, `C`. [src][run]
- **State exists only at checkpoint ledgers.** There is no bucket list for any ledger in between. [src]

### 1.3 Paths

`H` is `C` as 8 lowercase hex digits, or a bucket hash as 64 (`util/Fs.cpp:355-390`, `history/FileTransferInfo.cpp:43-59`, `history/HistoryArchive.cpp:182-211`): [src][run]

```
.well-known/stellar-history.json                     newest state
history/{H0H1}/{H2H3}/{H4H5}/history-{H}.json        state at C
ledger/../../../ledger-{H}.xdr.gz                    64 headers
transactions/../../../transactions-{H}.xdr.gz        transaction sets
results/../../../results-{H}.xdr.gz                  results
scp/../../../scp-{H}.xdr.gz                          SCP messages, optional
bucket/{h0h1}/{h2h3}/{h4h5}/bucket-{hash}.xdr.gz     state
```

Example, C = 6402623 = 0x0061b23f: `ledger/00/61/b2/ledger-0061b23f.xdr.gz`. [run]

The comment at `history/HistoryManager.h:68-83` is stale. It says `transaction/` and adds `0x` to names. The code and the live archive use `transactions/` and no `0x`. [src][run]

Sizes at this checkpoint: ledger 14,694 bytes; results 170,846; scp 21,312; transactions 6,692,255 (42.8 MB unpacked). [run]

**Gzip.** Core shells out to plain `gzip` (`historywork/GzipFileWork.cpp:31-38`). [src] Observed: a single member, FLG = 0x08, so a NUL-terminated file name follows the 10-byte header and must be skipped. [run]

### 1.4 The state file (HAS)

JSON, fields in this order (`history/HistoryArchive.h:100-105`, `:164-183`): [src][run]

```
{ "version": 2,
  "server": "stellar-core 30.1.0 (2b58...)",
  "currentLedger": 6402623,
  "networkPassphrase": "Test SDF Network ; September 2015",
  "currentBuckets":    [ {"curr": hex64, "next": {"state": 0}, "snap": hex64} x 11 ],
  "hotArchiveBuckets": [ same x 11 ] }
```

- Version 1 has no `hotArchiveBuckets`. Version 2 does (`history/HistoryArchive.h:84-86`). Other versions are rejected (`history/HistoryArchive.cpp:164-170`). [src]
- 64 zeros means an empty bucket. **There is no file for it.** [src]
- `next` describes an unfinished merge. It is not part of any hash. [src][run]
- Files are uploaded first and the HAS last (`historywork/PutSnapshotFilesWork.cpp:57-71`), so anything a HAS names should already exist. [src]
- The HAS is not signed or hashed. It is a list of claims, proven by step 6 in section 3.5. So the JSON parser can be crude: take the 44 hex strings that follow `"curr"` and `"snap"`, in order. A parsing mistake fails the hash check. [src][run]

### 1.5 Delay

Core publishes as soon as the checkpoint ledger closes. `PUBLISH_TO_ARCHIVE_DELAY` defaults to 0 (`main/Config.cpp:187`, `history/HistoryManagerImpl.cpp:359-367`). [src]

[run] The HAS appeared about 11 s after close, for two checkpoints. Ledgers close every 5.0 s, so checkpoints come every 320 s and archive state is between about 11 and 331 s old.

---

## 2. File formats

All integers are big-endian XDR. [src][run]

### 2.1 Record marking

Every `.xdr` file is a sequence of records (`util/XDRStream.h:28-38`, `:110-124`): [src][run]

```
u32 mark        bit 31 always 1, low 31 bits = body length
body            that many bytes of XDR
```

There is no file header, count or trailer. [src][run]

### 2.2 `ledger`: LedgerHeaderHistoryEntry

`ledger.x:303-315`. One record per ledger, ascending. [src][run]

```
0        32   hash            = SHA256(header)
32       n    LedgerHeader
32+n     4    ext = 0
```

LedgerHeader (`ledger.x:100-138`), offsets inside the header: [src][run]

```
0        4    ledgerVersion
4        32   previousLedgerHash
36       v    StellarValue, variable length
36+v     32   txSetResultHash
+32      32   bucketListHash
+64      4    ledgerSeq
+68      8    totalCoins
+76      8    feePool
+84      4    inflationSeq
+88      8    idPool
+96      4    baseFee
+100     4    baseReserve
+104     4    maxTxSetSize
+108     128  skipList[4]
+236     4    ext (0, or 1 followed by u32 flags and i32 0)
```

StellarValue (`ledger.x:13-74`). Type 3 is [src][run], the others [src]:

```
32 txSetHash | u64 closeTime | u32 nUpgrades | n * (u32 len, bytes, pad) | u32 type | variant

type 0 BASIC            nothing
type 1 SIGNED           sig
type 2 EMPTY_TX_SET     32 txSetHash | 32 previousLedgerHash | u32 previousLedgerVersion | sig
type 3 SIGNED_MS        u64 closeTimeMs | sig
type 4 EMPTY_TX_SET_MS  u64 closeTimeMs | 32 txSetHash | 32 previousLedgerHash | u32 previousLedgerVersion | sig

sig = u32 0 | 32 nodeID | u32 64 | 64 signature
```

[run] All 64 records used type 3 with no upgrades: `v` = 160, header 436 bytes, body 472. **Do not hard-code these.** An upgrade ledger gave a 544-byte body.

`skipList` holds earlier **bucketListHash** values, not header hashes (`bucket/BucketManager.cpp:1295-1318`), whatever the comment at `ledger.x:123-127` suggests. [src] [run] `skipList[0]` equals the bucketListHash of ledger 6402600. It cannot be used to skip along the header chain. [src]

### 2.3 `transactions`: TransactionHistoryEntry

`ledger.x:273-287`. With a generalized set, which is every current ledger (`history/CheckpointBuilder.cpp:102-116`): [src][run]

```
0     4    ledgerSeq
4     32   legacy previousLedgerHash, zeros
36    4    legacy count, 0
40    4    ext = 1
44    ..   GeneralizedTransactionSet, to the end of the body
```

The generalized set starts `u32 1 | 32 previousLedgerHash | phases` (`ledger.x:252-257`). [src][run]

### 2.4 `results`: TransactionHistoryResultEntry

`ledger.x:289-301`, `:259-269`. [src][run]

```
0     4    ledgerSeq
4     4    count
8     ..   count * { 32 transactionHash | TransactionResult }
end-4 4    ext = 0
```

**Ledgers with no transactions have no record in `results` or `transactions`** (`history/CheckpointBuilder.cpp:140-147`). Match on `ledgerSeq`, never on position. For a missing one the expected hash is that of an empty set, SHA256(00000000) (`historywork/VerifyTxResultsWork.cpp:88-121`). [src]

### 2.5 `scp`: SCPHistoryEntry

`ledger.x:319-338`, `scp.x:33-85`. [src][run]

```
u32 0 | u32 nQsets | SCPQuorumSet * n | u32 ledgerSeq | u32 nMsgs | SCPEnvelope * n
SCPEnvelope  = SCPStatement | u32 64 | 64 signature
SCPStatement = u32 0 | 32 nodeID | u64 slotIndex | u32 type | pledges
EXTERNALIZE (type 2) pledges = u32 counter | u32 valueLen | StellarValue | u32 nH | 32 commitQuorumSetHash
SCPQuorumSet = u32 threshold | u32 n | n * (u32 0, 32 key) | u32 nInner | SCPQuorumSet * nInner
```

The file is absent if there were no messages (`history/StateSnapshot.cpp:97-101`). [src] [run] 64 entries, each with 3 EXTERNALIZE envelopes and one quorum set.

### 2.6 `bucket`: BucketEntry and HotArchiveBucketEntry

`entries.x:671-734`. Both kinds of bucket use the framing in 2.1. The first `i32` of each body is the entry type: [src][run]

| Type | Live bucket | Hot archive bucket |
|---:|---|---|
| -1 | METAENTRY: BucketMetadata | METAENTRY: BucketMetadata |
| 0 | LIVEENTRY: LedgerEntry, updated | ARCHIVED: LedgerEntry |
| 1 | DEADENTRY: **LedgerKey**, deleted | LIVE: **LedgerKey**, restored, so no longer archived |
| 2 | INITENTRY: LedgerEntry, created | does not occur |

The same number means different things in the two lists. Type 0 or 2 is followed by a full entry, type 1 by a key only. [src][run]

**META** is the first record (`bucket/BucketOutputIterator.cpp:45-73`): `ffffffff | u32 ledgerVersion | u32 1 | u32 bucketListType`, 0 for live and 1 for hot. [src][run] The version is that of the last merge: L10 curr still says 29. [run] With `ext = 0` the last field is absent. [src]

**LedgerEntry** is `u32 lastModifiedLedgerSeq | u32 LedgerEntryType | data | ext` (`entries.x:548-586`). Types: 0 ACCOUNT, 1 TRUSTLINE, 2 OFFER, 3 DATA, 4 CLAIMABLE_BALANCE, 5 LIQUIDITY_POOL, 6 CONTRACT_DATA, 7 CONTRACT_CODE, 8 CONFIG_SETTING, 9 TTL (`entries.x:92-104`). [src][run]

#### One account

Offsets in the record body, after the 4-byte mark (`entries.x:190-217`): [src][run]

```
LIVE or INIT                           DEAD
0    4   0 or 2                        0    4   1
4    4   lastModifiedLedgerSeq         4    4   0 = ACCOUNT
8    4   0 = ACCOUNT                   8    4   0 = ed25519
12   4   0 = ed25519                   12   32  account key
16   32  account key
48   8   balance, i64 stroops
56   8   seqNum, i64
64   4   numSubEntries
68   ..  inflationDest, flags, homeDomain, thresholds, signers, ext
```

Balance and sequence are at fixed offsets, so no full decoder is needed. Accounts are not in the hot archive. [src] None in its L0 to L6. [run]

#### One contract-data entry

Build the LedgerKey first (`entries.x:588-651`): [src][run]

```
LedgerKey = 00000006 | SCAddress | SCVal key | u32 durability        K bytes in all
SCAddress of a contract = 00000001 | contractID[32]
durability              = 0 temporary, 1 persistent

contract instance, K = 48:
  00000006 | 00000001 | contractID[32] | 00000014 | 00000001
```

Record body (`entries.x:490-497`): [src][run]

```
LIVE or INIT (hot: ARCHIVED)           DEAD (hot: LIVE)
0     4    0 or 2 (hot: 0)             0    4   1
4     4    lastModifiedLedgerSeq       4    K   LedgerKey
8     4    6 = CONTRACT_DATA
12    4    0, ExtensionPoint
16    K-4  contract | key | durability
12+K  ..   val, an SCVal
end-4 4    ext, 0 or 1 plus sponsorship
```

**The four zero bytes at offset 12 are not in the key**, so a plain prefix compare fails. Match like this: [src][run]

```
type 0 or 2:  u32 at 8 == 6  and  body[16 .. 12+K] == LedgerKey[4 .. K]
type 1:       body[4 .. 4+K] == LedgerKey[0 .. K]
```

XDR is self-delimiting, so equality over the full key length cannot be a false match. [src] Checked over the 39,220 live and 5,513 dead contract-data records in L0 to L2: every dead body was exactly 4 + K bytes, and no key appeared twice in one bucket. All 278 contract instance keys had K = 48. [run]

If `ext` is 1, more bytes follow the 1, so `ext` is not always the last 4 bytes. Decode `val` forward from `12+K`. [src]

#### Hot archive

Same framing, META, sort order and hash rule as a live bucket. Only the meaning of types 0 and 1 differs. It holds CONTRACT_DATA and CONTRACT_CODE. [src] Section 8.3 has a complete 216-byte hot archive bucket with one record of each type. [run]

#### Setting record

`type | lastModified | 8 | ConfigSettingID | value | ext`. [src][run]

Largest bodies seen: account 1,792 bytes; contract data 65,532; contract code 130,836; config 1,924. [run] A streaming reader needs a 32 KB inflate window and one record buffer.

### 2.7 Sort order inside a bucket

META first, then by LedgerEntryType, then by key fields. LIVE, INIT and DEAD do not affect order (`bucket/LedgerCmp.h:59-126`, `:141-264`). [src] One key appears at most once per bucket. [src][run]

- Accounts come first in every bucket and are ordered by raw 32-byte key. The search for a match can stop once the key is passed, but hashing must go on to the end of the file. [src][run]
- CONFIG_SETTING comes after contract data and code, and before TTL, at 55% to 92% of the compressed file. [src][run]
- **CONTRACT_DATA is not in memcmp order of its XDR.** The comparison is by field (`reference/xdrpp/xdrpp/types.h:982-1045`): strings and byte arrays compare content before length, and signed integers compare as signed. [src] 414 of 44,727 adjacent pairs in L0 to L2 break memcmp order. Example: symbol `rounds` with symbol `USDC` sorts before `rounds` with `XLM`. For contract data, scan for equality across the whole type 6 section instead of stopping early. [run]

### 2.8 Which level wins

The live list has 11 levels, each with `curr` and `snap`. Search from newest to oldest (`bucket/BucketListSnapshot.cpp:314-331`): [src]

```
L0 curr, L0 snap, L1 curr, L1 snap, ... L10 curr, L10 snap
```

**The first bucket containing the key wins, whatever the record type. Stop there** (`bucket/BucketListSnapshot.cpp:289-305`). [src]

| First match | Meaning |
|---|---|
| LIVE or INIT | This is the current value |
| DEAD | The entry does not exist. **Do not continue down**, an older copy may still be there |
| None in any bucket | The entry does not exist |

- INIT and LIVE are the same to a reader. INIT only tells merges that no older copy exists (`bucket/LiveBucket.cpp:199-209`). [src]
- Tombstones are dropped only at the last level (`bucket/BucketListBase.cpp:579-582`). [src]
- Stale copies are normal, not rare. Friendbot's account is in **all 21** live buckets, and `lastModifiedLedgerSeq` falls at every step from L0 curr (6402623) to L10 curr (5417643). The root account is in 5 buckets, newest first in the same way. [run]

**Contract data, full decision.** Search the live list first, then: [src]

| Live list | Then | Result |
|---|---|---|
| LIVE or INIT | TTL has `liveUntilLedgerSeq >= ledger` | Live, use the value |
| LIVE or INIT, persistent | TTL is lower | Archived but not yet evicted. Needs a restore |
| LIVE or INIT, temporary | TTL is lower | Gone |
| DEAD or none, temporary | | Gone |
| DEAD or none, persistent | Search the hot archive list, same order, first match wins | type 0: archived, value in the record. type 1 or none: does not exist |

- The TTL entry is a separate live-list lookup. Its LedgerKey is `00000009 | SHA256(LedgerKey XDR)` (`ledger/LedgerTypeUtils.cpp:31-38`), and the liveness test is at `:18-22`. A TTL body is `type | lastModified | 9 | keyHash[32] | u32 liveUntilLedgerSeq | ext`. [src][run] Keys computed this way matched 38,639 TTL entries in L0 to L2. [run] Vector in 8.6.
- The entry and its TTL can be in different buckets. Extending a TTL does not rewrite the entry. Of 278 contract instance records in L0 to L2, only 87 had their TTL there too. [run]
- Eviction deletes the entry and its TTL from the live list, and writes persistent entries to the hot archive (`bucket/BucketManager.cpp:1250-1291`). [src]
- The hot archive is 901,461,577 bytes compressed. [run]
- An entry that was archived may have no DEAD record left: when files merge, an INIT and a later DEAD cancel out (`bucket/LiveBucket.cpp:285-300`). [src] Of 14,336 archived XLM balances in the hot archive's L9 snap, 284 had none in the live one. [run]
- Both lists move entries down at the same ledgers, so an archived entry is in the file at the same place in the hot archive as its DEAD record in the live list. In L4 snap, L5 curr, L8 snap, L9 curr and L9 snap that held for all 21,760 archived XLM balances but those 284. [run]
- So `wallet/worker.js` searches the two in pairs, from the newest, and takes the first value it finds. It skips DEAD records, which is right only because neither Stellar's own token contract nor the one in `coins/` ever deletes a contract's balance. Tried on a live wallet, an archived one, and an archived one without a DEAD record. [run]

---

## 3. Verification chain

### 3.1 Bytes hashed at each step

All hashes are SHA-256. Every row is [src][run].

| # | Value | Input | Source |
|---|---|---|---|
| 1 | Bucket hash = file name | The entire **uncompressed** file, **4-byte marks included** | `util/XDRStream.h:163-167`, `historywork/VerifyBucketWork.cpp:55-126` |
| | Empty bucket | 32 zero bytes, not a hash of anything | `bucket/BucketOutputIterator.cpp:183-194` |
| 2 | Level hash | `curr[32] \|\| snap[32]` | `bucket/BucketListBase.cpp:34-42` |
| 3 | List hash | 11 level hashes, level 0 first, 352 bytes | `bucket/BucketListBase.cpp:509-518` |
| 4 | `bucketListHash` | `liveListHash \|\| hotListHash`, from protocol 23 | `bucket/BucketManager.cpp:1106-1124` |
| 5 | Header hash | LedgerHeader XDR: record body without the first 32 and last 4 bytes | `history/CheckpointBuilder.cpp:172-175` |
| 6 | `previousLedgerHash` | Header hash of ledger N-1 | `catchup/VerifyLedgerChainWork.cpp:40-58` |
| 7 | `txSetResultHash` | TransactionResultSet XDR: results body without the first 4 and last 4 bytes, **no mark** | `ledger/LedgerManagerImpl.cpp:1884` |
| 8 | `txSetHash` | GeneralizedTransactionSet XDR: transactions body from offset 44 | `herder/TxSetFrame.cpp:783` |

Buckets are the only files where record marks are hashed. [src][run]

The `hash` field in a `ledger` record is a claim. Recompute it. [src]

### 3.2 What a signature proves

An SCP EXTERNALIZE for slot N signs a StellarValue, which contains the transaction set hash, close time and upgrades. **It does not contain header N, its bucketListHash or its txSetResultHash.** Those are the outcome of applying N. [src][run]

Header N is committed to by ledger N+1, because set N+1 names it: [src][run]

```
validator signature on slot N+1
  -> StellarValue(N+1).txSetHash
  -> GeneralizedTransactionSet(N+1).previousLedgerHash
  =  SHA256(header N)
  -> bucketListHash(N), txSetResultHash(N), previousLedgerHash(N)
```

Core anchors its own catchup the same way (`catchup/LedgerApplyManagerImpl.cpp:435-448`). [src]

**Consequence.** A checkpoint ends at C, and nothing in its files proves header C. [src] There are two ways to get ledger C+1. The first is what `anchor` in `src/client.c` does for any ledger, see `02-overlay-transactions.md` sections 4 and 5.1. It was not tried for a checkpoint's state. The second is [run]:

| Way | Cost | Wait |
|---|---|---|
| Overlay: SCP messages and `GET_TX_SET` for slot C+1 | One tx set, 806 KB for this one | None. C+1 closes 5 s after C, before the files appear. Must be captured then: peers keep about 12 slots (`main/Config.cpp:209`) |
| Next checkpoint: its `scp` file and the first record of `transactions` | 21 KB, plus a 135 KB prefix of the 4.7 MB file [run] | 320 s more |

The second is not an early-exit problem: a transaction set is hashed on its own, not as part of its file. [src][run]

**Empty-set values.** For types 2 and 4 the outer `txSetHash` is 32 zero bytes (`herder/HerderSCPDriver.cpp:594-598`, `:736`). There is no set to fetch, and `previousLedgerHash` is read from the signed value itself. Possible from protocol 28 (`util/ProtocolVersion.h:80`). [src] Not seen live. [not checked]

### 3.3 Signatures

[src][run] Ed25519 over the raw message, no prehash. `networkID` = SHA256(passphrase) = `cee0302d59844d32bdca915c8203dd44b33fbb7edc19051ea37abedf28ecd472`.

```
SCP envelope:       networkID || 00000001 || SCPStatement XDR         herder/HerderImpl.cpp:2880-2904
lcValueSignature:   networkID || 00000004 || txSetHash || u64 closeTime [|| u64 closeTimeMs]
                                                                     herder/HerderImpl.cpp:2905-2930
```

`closeTimeMs` is included only for types 3 and 4. For types 2 and 4, `txSetHash` is the proposed one inside the variant. [src]

**Check the envelope signature.** `lcValueSignature` only shows who proposed the value, not that it was agreed. [src]

### 3.4 Trust root

Three public keys compiled into the client (`docs/stellar-core_testnet.cfg`). [src][run] Their own quorum set, from the live `scp` file, is 2 of 3:

```
sdftest1  GDKXE2OZMJIPOSLNA6N6F2BVCI3O777I2OOC4BV7VOYUEHYX7RTRYA7Y  d57269d96250f7496d079be2e8351236efffe8d39c2e06bfabb1421f17fc671c
sdftest2  GCUCJTIYXSOXKBSNFGNFWW5MUQ54HKRPGJUTQFJ5RQXZXNOLNXYDHRAP  a824cd18bc9d75064d299a5b5baca43bc3aa2f326938153d8c2f9bb5cb6df033
sdftest3  GC2V2EFSXN6SQTWVYA5EPJPBWWIMSD2XQNKUOHGEKB535AQE2I6IXV2Z  b55d10b2bb7d284ed5c03a47a5e1b590c90f578355471cc4507bbe8204d23c8b
```

Do not take the quorum set from the archive. A hostile host could supply its own. [src]

### 3.5 From an agreed header hash to the bucket files

`H` is a header hash that consensus vouched for, taken from slot N+1. **For state, N must be a checkpoint ledger**: `N % 64 == 63`. [src]

1. **Get H.** From slot N+1, with at least 2 of the 3 keys signing the same value bytes and `slotIndex = N+1`. Check SHA256(set N+1) = `txSetHash`, then H = bytes 4..36 of the set. [src][run] For an empty-set value, H is in the value itself. [src]
2. **Header.** Read `ledger-{N}`. Find the record where SHA256(body[32 .. len-4]) = H. [src][run]
3. **bucketListHash.** Walk that header: [src][run]

```
header +0        4    ledgerVersion
       +4        32   previousLedgerHash
       +36       v    StellarValue        parse it, do not assume v
       +36+v     32   txSetResultHash
       +68+v     32   bucketListHash      v = 160 today, so offset 228
       +100+v    4    ledgerSeq           check it equals N
```

4. **State file.** Fetch `history/{aa}/{bb}/{cc}/history-{N}.json`. It is JSON, not gzip. [src][run]
5. **44 hashes.** `L[i].curr`, `L[i].snap` for the live list and `A[i].curr`, `A[i].snap` for the hot archive, i = 0..10, decoded from hex to 32 bytes. An all-zero hash stays 32 zero bytes. [src][run]
6. **Recompute and compare.** [src][run]

```
liveLevel[i] = SHA256(L[i].curr || L[i].snap)                        64 bytes in
hotLevel[i]  = SHA256(A[i].curr || A[i].snap)                        64 bytes in
liveHash     = SHA256(liveLevel[0] || liveLevel[1] || ... [10])      352 bytes in
hotHash      = SHA256(hotLevel[0]  || hotLevel[1]  || ... [10])      352 bytes in
SHA256(liveHash || hotHash) == bucketListHash                        64 bytes in
```

   If it matches, all 44 bucket names are proven. [src]
7. **Bucket file.** For a non-zero hash `h`: `bucket/{h[0..2]}/{h[2..4]}/{h[4..6]}/bucket-{h}.xdr.gz`. Inflate it and feed every output byte, marks included, to SHA-256, to the end of the file. The result must equal `h`. **Use no record from it until then.** [src][run]

The hot archive hashes are needed in step 6 even when only the live list is searched. The hot archive files are not. [src][run]

A hostile host can then only withhold data or serve an old checkpoint. To catch the second, compare N with the current slot from the overlay, or `closeTime` with a clock. [src]

**Result.** Step 1 passed for 6402623, with slot 6402624 taken from the next checkpoint's files. Steps 2 to 6 passed for 6402623 and 6402687. Step 7 passed for all 21 live buckets of 6402623. Section 8 has every value needed to test steps 2 to 6 offline. [run]

---

## 4. Finding one entry with the least data

### 4.1 Every live bucket

Checkpoint 6402623. [run] "Accounts end at" is the compressed offset by which all account records have been read. It is exact from L0 curr to L3 curr. The others are where a reader that takes blocks had got to: up to 17 KB too high where both were measured.

| Bucket | Hash starts | Compressed | Cumulative | Uncompressed | Accounts end at | Account records |
|---|---|---:|---:|---:|---:|---:|
| L0 curr | `b1662e8a` | 134,282 | 134,282 | 518,960 | 4,399 | 85 |
| L0 snap | `d0893433` | 114,718 | 249,000 | 465,176 | 4,424 | 88 |
| L1 curr | `7b636e9f` | 471,041 | 720,041 | 1,740,344 | 8,228 | 153 |
| L1 snap | `6518dc48` | 483,474 | 1,203,515 | 1,785,380 | 8,752 | 163 |
| L2 curr | `40f5cb40` | 1,710,673 | 2,914,188 | 5,323,024 | 29,301 | 518 |
| L2 snap | `f982ae6c` | 534,678 | 3,448,866 | 1,950,044 | 32,530 | 594 |
| L3 curr | `0456086b` | 376,140 | 3,825,006 | 1,655,308 | 52,166 | 949 |
| L3 snap | `26407f5f` | 1,132,153 | 4,957,159 | 3,659,216 | 114,218 | 1,795 |
| L4 curr | `7fb75a1e` | 2,619,258 | 7,576,417 | 8,555,000 | 113,681 | 1,729 |
| L4 snap | `2b6291be` | 9,977,226 | 17,553,643 | 29,744,204 | 311,300 | 4,908 |
| L5 curr | `c0ec75d0` | 19,222,067 | 36,775,710 | 57,137,720 | 483,991 | 8,205 |
| L5 snap | `e60971d8` | 42,657,420 | 79,433,130 | 126,912,900 | 811,510 | 13,778 |
| L6 curr | `098171e9` | 38,512,625 | 117,945,755 | 113,883,340 | 1,821,149 | 30,842 |
| L6 snap | `e341077f` | 30,227,434 | 148,173,189 | 85,559,440 | 2,740,785 | 48,416 |
| L7 curr | `2a48a354` | 107,718,591 | 255,891,780 | 307,519,328 | 4,547,809 | 83,281 |
| L7 snap | `7cd3331d` | 75,150,894 | 331,042,674 | 220,610,596 | 5,163,037 | 91,660 |
| L8 curr | `2ecb994a` | 131,448,494 | 462,491,168 | 373,040,276 | 17,982,241 | 322,761 |
| L8 snap | `d887db1c` | 94,853,147 | 557,344,315 | 292,000,520 | 18,833,321 | 339,170 |
| L9 curr | `a997ed6a` | 82,977,369 | 640,321,684 | 245,098,240 | 18,138,030 | 323,119 |
| L9 snap | `d130a868` | 190,850,763 | 831,172,447 | 559,141,532 | 39,321,600 | 722,621 |
| L10 curr | `8e9fa24f` | 479,553,274 | 1,310,725,721 | 1,296,481,548 | 235,656,634 | 4,483,131 |

L10 snap is empty. Unpacked total: 3,732,782,096 bytes. [run]

Bucket sizes change with load. L0 to L2 together at 51 checkpoints over 64,000 ledgers: 344,012 to 4,812,737 bytes, half of them below 1.21 MB. The checkpoint in the table is a heavy one: 4 of the 51 were heavier. [run]

L0 to L2 cover at least the last 64 ledgers. At 6402623, L2 snap ended at 6402571 and L3 curr at 6402539, so anything changed since 6402540 is in L0 to L2. [run]

### 4.2 Size and time for one key

A full verified lookup of an old account, one connection, buckets in order, each streamed through inflate, SHA-256 and a record walk. Every hash matched and the account was found in L10 curr. [run]

| Search ends at | Downloaded | Elapsed |
|---|---:|---:|
| L0 curr | 134,282 | 0.3 s |
| L2 snap | 3,448,866 | 1.4 s |
| L4 snap | 17,553,643 | 2.4 s |
| L5 snap | 79,433,130 | 3.5 s |
| L6 curr | 117,945,755 | 4.2 s |
| L7 snap | 331,042,674 | 7.3 s |
| L8 snap | 557,344,315 | 10.0 s |
| L9 snap | 831,172,447 | 13.4 s |
| L10 curr | 1,310,725,721 | **18.9 s** |

One run, on one fast connection averaging about 69 MB/s, on a Mac, with zlib and Apple's SHA-256. On other links, scale by bandwidth: at 10 MB/s the full search is about 131 s of transfer. Speed with `legacy/src/inflate.c` and `src/sha2.c` over 3.7 GB unpacked was not measured. [not checked]

Worst cases: [run]

| Case | Verified | Unverified, stopping early |
|---|---:|---:|
| (a) Account created or changed in the last checkpoint | 3,448,866 | 87,634 |
| (b) Account untouched for months | 1,310,725,721 | about 346 MB |
| Proving an account does **not** exist | 1,310,725,721 | about 346 MB |
| Contract data, live list only | 1,310,725,721 | not measured |
| Contract data, both lists | 2,212,187,298 | not measured |
| (c) A static CONFIG_SETTING | 1,310,725,721 | about 1.03 GB |

Contract data also needs its TTL. Look for both keys in the same pass. [src]

For (a), add the wait for the checkpoint, up to about 331 s. [run]

First bucket holding each setting. Names: `config.x:391-414`. [run]

| ID | Setting | Found in | Verified cost |
|---|---|---|---:|
| 13 | Eviction iterator | L0 curr | 134 KB |
| 12 | Soroban state size window | L2 snap | 3.4 MB |
| 2 | Ledger cost | L6 snap | 148 MB |
| 6, 7 | CPU and memory cost parameters | L9 snap | 831 MB |
| 0, 1, 3, 4, 5, 8, 9, 10, 11, 14, 15, 16, 17, 19 | The rest | L10 curr | 1.31 GB |

18 and 20 were not present in any bucket. [run] ID 12 is rewritten every 64 ledgers (`ledger/NetworkConfig.cpp:2492-2530`), so it is always in L0 to L2. [src][run]

### 4.3 Better: do not look it up

**Settings: pin and watch.** Settings change only by a network upgrade, except IDs 12 and 13 (`ledger/NetworkConfig.cpp:1717-1728`). Upgrades are listed in the header's StellarValue. [src] So:

1. Once, at build time, read all settings verified at ledger P. Compile them in with P. [run]
2. At run time, walk verified headers from P. Look for upgrade type 6 CONFIG, 1 VERSION, or 7 MAX_SOROBAN_TX_SET_SIZE (`ledger.x:145-180`). A version upgrade can also rewrite settings (`herder/Upgrades.cpp:1225-1264`). [src]
3. No such upgrade: the pinned values are still exact. [src]
4. If there is one, fetch L0 to L2 of the next checkpoint and take every type 8 record whose `lastModifiedLedgerSeq` is the upgrade ledger. [run]

Cost: 14.7 KB per checkpoint, about 4 MB per day of gap. [run]

[run] Setting 2 has lastModified 6391398, and header 6391398 carries exactly one upgrade, type 6. Header 6406590 carries the next one, also type 6. Step 4 for it: the checkpoint after it, 6406591, has setting 2 in L0 curr with lastModified 6406590 and a new state target, 13000000000. L0 to L2 were 770,599 bytes.

An upgrade body is `u32 6 | 32 contractID | 32 contentHash`. It does not contain the new values. [src][run]

**Accounts: follow from creation.** An account the client created has a known sequence (section 5). [src][run] To follow any account, read it once verified, then read L0 to L2 at every checkpoint, 0.3 to 4.8 MB each. Do not miss one, or older levels are needed again. [not checked]

### 4.4 Range requests: a hint, not a proof

[run] A prototype jumped into the middle of a gzip file by Range request and searched from there. It found 12 of 12 random accounts of L10 with 3.5 to 8.0 MB in 57 to 102 requests, instead of 1.31 GB. But no partial read can be checked against a bucket hash, and neither the balance nor the sequence number was ever recovered whole. So it can say that an account exists, without proof, and no more.

### 4.5 Is unverified data ever acceptable?

These are judgements from the rules above, not test results. [src]

- **Sequence number: yes.** A wrong one gives txBAD_SEQ and costs nothing.
- **Fees and limits: only with a cap in the client.** A hostile host could inflate a fee.
- **Balance, contract data, "payment received": no.**

---

## 5. Sequence numbers without reading state

### 5.1 Starting value

A new account's seqNum is `ledgerSeq << 32`, where ledgerSeq is the ledger that created it (`transactions/TransactionUtils.cpp:1017-1025`, `transactions/CreateAccountOpFrame.cpp:74`, `:94`). The first transaction uses `(ledgerSeq << 32) + 1`. [src]

[run] Account `GCS6UYJNFU74CHJIN654XM6S4ISR4XSRC3S2XH2OBEHGG7CTDK25OCLO`, created in 6402623: stored seqNum 27499056393617408 = 6402623 << 32.

An account that was removed and created again starts from the new ledger. [src] The root account shows it: created again in 5787059, its sequence restarted at 5787059 << 32 = 24855229145022464. [run]

### 5.2 From the overlay

All of 5.2 is [src]. It was not exercised over the overlay.

1. Watch transaction sets for a CREATE_ACCOUNT naming the account.
2. The slot N whose agreed value names that set is the creation ledger.
3. Next sequence = `(N << 32) + 1`.

Inclusion does not prove success. If creation failed, the account does not exist and a transaction from it gets txNO_ACCOUNT. To be sure, check the result (section 7).

After that, count: each included transaction sets seqNum to its own sequence, even if it fails. BUMP_SEQUENCE can raise it further (`transactions/BumpSequenceOpFrame.cpp:50-55`).

### 5.3 Not knowing it at all

With PRECOND_V2 and `minSeqNum` set, the sequence check passes when (`transactions/TransactionFrame.cpp:1581-1605`): [src]

```
minSeqNum <= account.seqNum < tx.seqNum     and     tx.seqNum != currentLedger << 32
```

So `minSeqNum = 0` with a large enough `seqNum` works for any account. Afterwards the account's sequence is `tx.seqNum`. [src]

[run] Two transactions by others used `minSeqNum = 0` and seqNum 2^62 and succeeded, in ledgers 6402683 and 6402685 (inner hashes in 8.7). The accounts' earlier sequences were not checked.

**Choose the value with care.** It can never go back down. [src]

- 2^62 uses up most of the range, and the account can never be merged: merge is refused when seqNum >= currentLedger << 32 (`transactions/MergeOpFrame.cpp:55`). [src]
- `(L << 32) + 1`, with L a recent closed ledger, is above any sequence the account reached normally, and does not block a later merge. `src/tx.c` sends every transaction with a last ledger this way, with L the last ledger in which it is valid (`pick` in `src/client.c`), so a merge has to wait until L has passed. The merge was not tried. The number is too low only if the account was bumped higher on purpose.

This gives up replay ordering between the client's own transactions. Send one at a time. [src]

---

## 6. First XLM on testnet

### 6.1 The root account

Its secret seed is the networkID, SHA256 of the passphrase, so **anyone can sign for it** (`ledger/LedgerManagerImpl.cpp:472`). At genesis it holds all 100 billion XLM (`:484-490`). [src]

```
GBRPYHIL2CI3FNQ4BXLFMNDLFJUNPU2HY3ZMFSHONUCEOASW7QC7OX2H
```

[run] At ledger 6402623, verified, found in L6 curr:

| Field | Value |
|---|---|
| Balance | 196,949,999,400 stroops = 19,694.99994 XLM |
| seqNum | 24855229145022470 |
| Last modified | ledger 6394568 |
| Signers, subentries | none, 0. Master key active |

So it exists and is usable today. It is not something to depend on: any stranger can empty it at any time. [src][run]

It has been removed and created again before: friendbot made it anew in ledger 5787059. [run]

### 6.2 Friendbot

`GAIH3ULLFQ4DGSECF2AR555KZ4KNDGEKN4AFI4SU2M7B43MGK3QJZNSR`. Funded by root at ledger 162. Balance at 6402623: 164,879,256,278,566,319 stroops, about 16.5 billion XLM. [run] Its balance rose by about 15 billion XLM between ledgers 5417643 and 5941929. The source was not traced. [run]

[run] It sends CREATE_ACCOUNT with 10,000 XLM. The transaction source is a separate channel account and friendbot is the operation source. For an account that already exists it can send a payment instead (seen once, ledger 5806581).

Endpoints, called **without** an address: [run]

| Request | Reply |
|---|---|
| `http://friendbot.stellar.org/` | 404, plain text. Port 80 answers without a redirect |
| `https://friendbot.stellar.org/` | 400, "invalid address: must be a valid G or C address" |
| `http://horizon-testnet.stellar.org/friendbot` | 301 to HTTPS |

Whether plain HTTP funds a valid address was not tried. The differing replies suggest it does not. If so, friendbot needs TLS or a one-time manual step. [not checked]

### 6.3 Other paths

Every other path starts from an account that already has XLM: CREATE_ACCOUNT, payment, or a sponsored CREATE_ACCOUNT with starting balance 0. No other source was found. [src]

---

## 7. Transaction results

### 7.1 Which hash to look for

The plain form is [src][run], the fee bump form [src].

```
transaction:   SHA256(networkID || 00000002 || Transaction XDR)               transactions/TransactionFrame.cpp:154-175
fee bump:      SHA256(networkID || 00000005 || FeeBumpTransaction XDR)        transactions/FeeBumpTransactionFrame.cpp:616-622
```

A V0 envelope is hashed as type 2 with an extra `u32 0` before the transaction. [src]

If someone else wrapped the transaction in a fee bump, **`transactionHash` is the outer hash**. The client's own hash is in the inner result pair. [src][run]

### 7.2 Layout

`tx.x:2014-2131`. [src][run]

```
0    32   transactionHash
32   8    feeCharged, i64
40   4    code, i32
44   ..   code 0 or -1:    u32 nOps | OperationResult * n
          code 1 or -13:   32 innerHash | i64 0 | i32 innerCode | (u32 nOps | OperationResult * n if innerCode is 0 or -1) | u32 0
          anything else:   nothing
end  4    ext = 0
```

| Code | Name | Code | Name |
|---:|---|---:|---|
| 1 | txFEE_BUMP_INNER_SUCCESS | -9 | txINSUFFICIENT_FEE |
| 0 | txSUCCESS | -10 | txBAD_AUTH_EXTRA |
| -1 | txFAILED | -11 | txINTERNAL_ERROR |
| -2 | txTOO_EARLY | -12 | txNOT_SUPPORTED |
| -3 | txTOO_LATE | -13 | txFEE_BUMP_INNER_FAILED |
| -4 | txMISSING_OPERATION | -14 | txBAD_SPONSORSHIP |
| -5 | txBAD_SEQ | -15 | txBAD_MIN_SEQ_AGE_OR_GAP |
| -6 | txBAD_AUTH | -16 | txMALFORMED |
| -7 | txINSUFFICIENT_BALANCE | -17 | txSOROBAN_INVALID |
| -8 | txNO_ACCOUNT | -18 | txFROZEN_KEY_ACCESSED |

### 7.3 Finding it

Pairs are in **apply order, not hash order** (`ledger/LedgerManagerImpl.cpp:2832-2862`), and have no length prefix, so there is no binary search. [src][run]

- **Walk the pairs.** This needs the shape of every OperationResult type, since other people's transactions come first. `src/walk.c` has them in a table, and `find` accepts the hash only where a transaction's hash belongs. [src]
- **Do not just search the bytes for the hash.** Results name accounts and assets, and anyone can create an account with any 32 bytes as its address. So a copy of the hash can stand elsewhere, followed by bytes that look like a fee and a code. No transaction hash in the 64 records appeared twice in its own record. [run]

### 7.4 Proof

All four steps: [src][run]

1. Prove header N (section 3.5).
2. Find the record with ledgerSeq N in `results-{N|63}`.
3. Check SHA256(body[4 .. len-4]) = header N's `txSetResultHash`.
4. Find the hash and read the code.

To prove header N, either capture slot N+1 from the overlay, which anchors N directly, or anchor C and walk the header links back to N. [src][run]

**Absence is provable too.** If the record verifies and the hash is not in it, the transaction was not in ledger N. [src]

### 7.5 Contract calls

A successful INVOKE_HOST_FUNCTION result holds only 32 bytes: SHA256 of `InvokeHostFunctionSuccessPreImage`, which is the return value and the events (`tx.x:1880`, `ledger.x:552-556`, `transactions/InvokeHostFunctionOpFrame.cpp:979`). [src] **The return value itself is not in the archive.** The files in [spec/18](18-what-a-ledger-did.md) have it, with the events. Without them, either predict it and compare hashes, or have the contract write it to storage and read the entry.

---

## 8. Test vectors

All [run], checkpoint 6402623 unless noted.

### 8.1 Header 6402623

436 bytes:

```
0000001ef37330caa30a67c9cd42a1bdb03e0a3104f4d193388da8e887b186f6bc8f0bcde5222c31453ac26fc1f902c1920648d06fb3e0f6c7cdae7971928494
dcb79f44000000006b2bdd250000000000000003000001a2a357db7a00000000b55d10b2bb7d284ed5c03a47a5e1b590c90f578355471cc4507bbe8204d23c8b
00000040626ceb96a10e6828db77746a8a64aeb4de3f221a306ab98b81fa1a4e988baee5423e519ad8c53544665e467f8808e1af6ac5ceacdf5f17b8ca1787bf
500eac0a017e50e8e394835ec81d76847f909364da8e85b5185322967f61769eb75f5f5d641b869557dd36093947d034828ee55d573a1225000928f9af965f5f
b3d69fbb0061b23f0de0b6b3a7640000000073ee5b7473a600000000000000000015b6bf00000064004c4b40000000c87844aa443bde7fd6bf4ec57b8dd67dfd
9bf933711b3a415b25e7204d6854a82a1bfd2e0e9798948d990b2f30db349b76644bd3458e2ad70292486466dcb922b9d5d7a4567da8ab8a80295df1bc72ae44
d463358e81b19d660fabaacec5dcbae4d6a02ebdf48301f266aad9789ce3478871267623d5faa90b8f1c962b45ba7f5500000000
```

```
SHA256             8359ef57fb4197fec74b1932ee9b35fa4405aa3a01c4b33c5f0aed4254253c0f
previousLedgerHash f37330caa30a67c9cd42a1bdb03e0a3104f4d193388da8e887b186f6bc8f0bcd
txSetHash          e5222c31453ac26fc1f902c1920648d06fb3e0f6c7cdae7971928494dcb79f44
closeTime          1798036773      closeTimeMs 1798036773754
txSetResultHash    017e50e8e394835ec81d76847f909364da8e85b5185322967f61769eb75f5f5d   (header offset 196)
bucketListHash     641b869557dd36093947d034828ee55d573a1225000928f9af965f5fb3d69fbb   (header offset 228)
```

### 8.2 Bucket list hash

```
currentBuckets (live)
 0 curr b1662e8a15d593ae810a081692ca42385d84d59d4bf1fef4706b74d46cddae21
 0 snap d0893433459b03dfcb2e540163c8634a95e0bb09c66ff1c26307cae88604db89
 1 curr 7b636e9f784299a303dac2d37f7ac03150f60b1e26da9a0927005c7828b252ee
 1 snap 6518dc48e30046ac9b96eb3542fa662229aa1b7873359e1a5695df92f018de00
 2 curr 40f5cb40883bbd82f7da2307fd4ecfdc4588f4be9f9e625db0fc73ef9c594150
 2 snap f982ae6c91796b92e97a1932315fcffaadff5496c3a98687a7bb8f397b7e616f
 3 curr 0456086b9b1698f14b4c8b4a43e3db5f0914f431e7e664667e2e8886fd44e7ac
 3 snap 26407f5f0082864d23d31587eb756d12afca2cff4d400c2a2e8d107e235ca9f5
 4 curr 7fb75a1eb89cc4624e216c6f515db32528ee4777b58c9d7d8bb2292416303a35
 4 snap 2b6291beb8deb081ba492a42d7e54204e7015873d7f2568af2105f0eace51651
 5 curr c0ec75d011dbd2a68ed137f8c582ea16c600e50045cc4b6c771eae351676f3e4
 5 snap e60971d80fb739ad73072ac504fa1e8e1d28f07b5f704d4a991430076e06d19b
 6 curr 098171e94e7e662d38e4645335ec4aea1d708692d44ffa4364472b3028f60b49
 6 snap e341077f4bf7ab99f2297ecb69efdc0280de72d216ab29445db9f62f38b62347
 7 curr 2a48a3543da3a70df10942d386fced35b31b9eb8e4aeb73dbd0b982f09780f58
 7 snap 7cd3331d5a94bbb534d9ef4b7b8591d6d3be02077e07d5a8194c9fff3f86547f
 8 curr 2ecb994af07241f1feb3077aab209ee0aaa9a97807aafc4e9880a5185b1e5542
 8 snap d887db1c3be85a179817ebcaf44866fbae1ee5b30c63a4aac392133a564caa38
 9 curr a997ed6a8418803bd38f2a67d6d4d9d395d05d6d0630d5c45e1890798c68d668
 9 snap d130a8683933545ae1fd33548b325acccb95b0ce8a584fb649bb71194ade0afe
10 curr 8e9fa24fe77a056cb87d8175b93cd156085f1507d2d70cad0a86eec51f5e4685
10 snap 0 (32 zero bytes)
hotArchiveBuckets (hot)
 0 curr 5631730966f61ce9e200c20448ab01e631f707187e70b730ac6f6994f30604aa
 0 snap 5631730966f61ce9e200c20448ab01e631f707187e70b730ac6f6994f30604aa
 1 curr 5631730966f61ce9e200c20448ab01e631f707187e70b730ac6f6994f30604aa
 1 snap 5631730966f61ce9e200c20448ab01e631f707187e70b730ac6f6994f30604aa
 2 curr 5631730966f61ce9e200c20448ab01e631f707187e70b730ac6f6994f30604aa
 2 snap 7ea6ff9a2f06b7101c6196684786b73d3b6221c66cfaf06164f4c74d10bf18db
 3 curr 5631730966f61ce9e200c20448ab01e631f707187e70b730ac6f6994f30604aa
 3 snap 55038f0ae170221cc3de1dd8c3a9628f351fd837d87a8f62eebd01ba7a892863
 4 curr 6438567d66763a99bad480ea19b5e7b09884e932378985c55e99019bbe318222
 4 snap 79e7a295a2ab94dda949b106a3cd929eccd3c45138f26938f49018e2d9c5793d
 5 curr c852152374a75cdd7e0fd2dc13c440af0c8137add28ea4f51307ca33051bc965
 5 snap 560d35d7438a4c6c7de7ee4e81cad14bccf6bf142f311094c88ab7d83c78219c
 6 curr d60cbd9b9d4d591f63affd8c2e1990c1d177f9c2f75ac39a607b23c1a5718c85
 6 snap 417c03628313e9ca6f9a83c024cd74a7a7e5399d37a63c0541e37438ef4ba5fa
 7 curr 6b0bd1ba94de86512eb46fd1b00243b609ef0ea1bf489321d06adac4698a8601
 7 snap 6f5b55f1b2ad62ae9fbf4e7a2e2a5b81cf3d0b1629efbe7c548be011dfed3c4b
 8 curr c82e836158c46b2c1a9fff8baa97ad7823150de607d5b1de41f94d453c19c1b2
 8 snap 76d73d3abd7795b8e520b6aa8d30b72bf4e66da83aa5b655801ba58420ffe6ac
 9 curr 27d7554d99083e4ca4df4c55fe9682df2b9f7438190e8cfb28d14bbeb1260ca3
 9 snap 02b31131cca292b991e1ee1cc75dac0ea37c57990a7cccb30e457bc4eadc2cf8
10 curr 8925354848552e5cb9c0413172977cf4379e29277321ad33fb941cd5d029b3ad
10 snap 0 (32 zero bytes)
```

```
live list hash   c28022143730510f57c60aee33f2c76641f7d6687057f5aaa4b23647de88187a
hot list hash    40f6a2edf95b051bef91110a77445f6886b341c0dcbf190dc97a47012b220483
SHA256(both)     641b869557dd36093947d034828ee55d573a1225000928f9af965f5fb3d69fbb   = header.bucketListHash
```

### 8.3 Complete hot archive buckets

META only, 20 bytes unpacked, 110 as gzip:

```
80000010 ffffffff 0000001e 00000001 00000001
SHA256 = 5631730966f61ce9e200c20448ab01e631f707187e70b730ac6f6994f30604aa
```

Hot L2 snap, the whole 216-byte file, one record of each type:

```
80000010                                                          mark, 16 bytes
ffffffff 0000001e 00000001 00000001                               META, protocol 30, hot archive
80000094                                                          mark, 148 bytes
00000000 0061a127 00000006 00000000                               ARCHIVED, lastModified 6398247, CONTRACT_DATA, ext point
00000001 36e07fa759553850e2bd1990a4ccd7650c622fafc2b0650312f8921f2b811384   contract
00000010 00000001 00000002                                        key: SCV_VEC, present, 2 items
0000000f 00000007 42616c616e636500                                  SCV_SYMBOL "Balance"
00000012 00000001 d9997719ebea8b35edf21313c46a42d4783d1a986c2c42ccc6012005f358c26a   SCV_ADDRESS, contract
00000001                                                          durability, persistent
0000000a 0000000000000000 000000000001a9c8                        val: SCV_I128, 109000
00000000                                                          ext
80000028                                                          mark, 40 bytes
00000001 00000007 11cdda40602946392e499630711b306e7c2be46806603e61ec80011529d59df6   LIVE, CONTRACT_CODE key
SHA256 = 7ea6ff9a2f06b7101c6196684786b73d3b6221c66cfaf06164f4c74d10bf18db
```

### 8.4 SCP envelope, slot 6402623

Statement, 252 bytes, from node sdftest1:

```
00000000d57269d96250f7496d079be2e8351236efffe8d39c2e06bfabb1421f17fc671c000000000061b23f0000000200000001000000a0e5222c31453ac26f
c1f902c1920648d06fb3e0f6c7cdae7971928494dcb79f44000000006b2bdd250000000000000003000001a2a357db7a00000000b55d10b2bb7d284ed5c03a47
a5e1b590c90f578355471cc4507bbe8204d23c8b00000040626ceb96a10e6828db77746a8a64aeb4de3f221a306ab98b81fa1a4e988baee5423e519ad8c53544
665e467f8808e1af6ac5ceacdf5f17b8ca1787bf500eac0a0000000159d361aef699a1ca165dfcea7ebdedf8f9889c35cf76b35cfcb173cd72a2d669
signature c1051272a1d31def7457bf9091f886349e2503ac45b20f9a1c65e2fbbded517e1ba1f1ecba81f3f48169777d026089963f1d42e2900197dfa0c0214b069e820e
```

Quorum set hash `59d361aef699a1ca165dfcea7ebdedf8f9889c35cf76b35cfcb173cd72a2d669`: threshold 2, keys in the order sdftest2, sdftest3, sdftest1, no inner sets.

### 8.5 Anchor for header 6402623

From checkpoint 6402687: slot 6402624, 3 valid signatures. Its generalized set is 806,128 bytes, SHA256 `8de08c0aaa319c9dcde71bc1a377ad26d752bac8f82c3d974d0d7e1119b2fd6e`, and bytes 4..36 are `8359ef57...253c0f`, the hash in 8.1.

### 8.6 Contract data and its TTL

```
LedgerKey  000000060000000141e77163a4ef8e7d73eb881d20bdf769cd123496edf3da9310d3d3bc0e8c29cf0000001000000001000000020000000f0000000646696c6c656400000000000d00000020014823ad9bed152519da825ef6e4058ef23de4f6380440688546703460ef719600000000
SHA256     6437044a04a5c0046492c512e7fdf5acb3230adef083cbf6140445c8de87cf2f
TTL record 000000020061b23e000000096437044a04a5c0046492c512e7fdf5acb3230adef083cbf6140445c8de87cf2f0061b88b00000000
           INIT, lastModified 6402622, type 9, keyHash, liveUntilLedgerSeq 6404235, ext 0
```

A contract instance key, 48 bytes, and its TTL key hash:

```
LedgerKey  000000060000000121ce6784bee243971e9b31aa7cb0d426274412367b6b63767954fe7aff7c6c270000001400000001
SHA256     f7338d04c67040b28f5642bc39c702e2f54594695f34c27b609e6c2524318cb4
```

### 8.7 Transaction result

Friendbot creating the account in 5.1. Transaction, 168 bytes:

```
0000000080811fff7f12b178a00dbd7b0c5c45d73167d3fe41f8c62c010d88fc2cb73c7f000f4240005ba2e9000000e8000000010000000000000000000000000000000000000000000000010000000100000000107dd16b2c383348822e811ef7aacf14d1988a6f00547254d33e1e6d8656e09c0000000000000000a5ea612d2d3fc11d286fbbcbb3d2e2251e5e5116e5ab9f4e090e637c531ab5d7000000174876e80000000000
hash 7d63c9aff4072c77fcdcf8dd5c02364303e3ed7e66c45d309b2502efd92fab02
```

Its pair is at offset 456 of the 3,308-byte results body for ledger 6402623, index 3 of 29:

```
7d63c9aff4072c77fcdcf8dd5c02364303e3ed7e66c45d309b2502efd92fab02  transactionHash
0000000000000064                                                  feeCharged 100
00000000                                                          txSUCCESS
00000001 00000000 00000000 00000000                               1 op, opINNER, CREATE_ACCOUNT, SUCCESS
00000000                                                          ext
```

SHA256 of that body without its first and last 4 bytes is the `txSetResultHash` in 8.1.

Smaller entry for a unit test: ledger 6402644 in checkpoint 6402687, body 2,008 bytes, 19 results, hash `ca32c48c5cc1c1603ad361c35d64fb2af56b68e0f39268d2e4ef10a5f8c988ca`.

Empty result set: SHA256(00000000) = `df3f619804a92fdb4057192dc43dd748ea778adc52bc498ce80524c014b81119`.

`minSeqNum = 0` transactions (5.3): inner `e56c88d9ec30b36f2223c27949c3474e2f7d2240f7351f61ffaada59c7e641a5` in 6402683, and inner `820db6f83833ff01a6e5524aa66a868e82a995c4c17f47a2449a6d264f796524` in 6402685.

### 8.8 Precedence

Friendbot, key `107dd16b2c383348822e811ef7aacf14d1988a6f00547254d33e1e6d8656e09c`, in every live bucket. The correct answer is the first row.

| Bucket | lastModified | Balance, stroops |
|---|---:|---:|
| L0 curr | 6402623 | 164879256278566319 |
| L0 snap | 6402621 | 164880256278566319 |
| L1 curr | 6402619 | 164881556278566319 |
| L5 snap | 6400683 | 165533656278566319 |
| L9 snap | 5941929 | 215201085995254376 |
| L10 curr | 5417643 | 64486180565298356 |

### 8.9 Setting values at 6402623

| ID | Values |
|---|---|
| 0 | contractMaxSizeBytes 131072 |
| 1 | ledgerMaxInstructions 580000000, txMaxInstructions 400000000, fee rate 3, txMemoryLimit 41943040 |
| 2 | ledger: read entries 2000, read bytes 400000, write entries 2000, write bytes 297000. tx: 200, 200000, 200, 132096. Fees: read entry 781, write entry 1250, read 1 KB 223. State target 11000000000 (13000000000 since ledger 6406590). Rent fee low -17000, high 10000, growth 5000 |
| 3 | feeHistorical1KB 2029 |
| 4 | events size 16384, fee per 1 KB 2500 |
| 5 | ledgerMaxTxsSizeBytes 864000, txMaxSizeBytes 132096, fee per 1 KB 203 |
| 8, 9 | key size 250, entry size 65536 |
| 10 | maxEntryTTL 3110400, min temporary 720, min persistent 120960, persistent rent denominator 1215, temporary 2430, eviction scan 500000 from level 7, window sample size 30, period 64 |
| 11 | ledgerMaxTxCount 2000 |
| 14 | dependent tx clusters 3 |
| 15 | txMaxFootprintEntries 400, feeWrite1KB 437 |
| 16 | target close time 5000 ms |

---

## 9. What breaks a naive implementation

Each follows from sections 1 to 7 and has the evidence given there.

1. Trusting header C because the checkpoint's own SCP signatures verify. They do not cover it (3.2).
2. Using a record before the whole bucket has been hashed, or using a Range read as if verified.
3. Leaving the 4-byte marks out of a bucket hash, or putting them into any other hash.
4. Hashing only the live list. `bucketListHash` covers live and hot since protocol 23.
5. Requesting a file for an all-zero hash.
6. Ignoring DEAD and finding an older copy further down.
7. Indexing `results` or `transactions` by position. Empty ledgers are missing.
8. Fixed offsets past the StellarValue. Upgrades and value types move everything after it.
9. Comparing contract data keys with memcmp and stopping early.
10. Assuming results are sorted by hash.
11. Looking for an inner hash as `transactionHash` when the transaction was fee-bumped.
12. Expecting `Content-Encoding: gzip`, or skipping only 10 header bytes. A file name follows.
13. No read timeout. Large downloads can stall silently.
14. Reading the quorum set from the archive.
15. Not checking `slotIndex`, or not checking that the checkpoint is recent.

---

## 10. Open

Nothing here is being worked on.

**Affects state lookup**

1. Slot N+1 for a checkpoint from the **overlay**. `pq` proves results from it (`spec/18`), but nobody has used it to prove a checkpoint's state. Here the anchor was proven from the next checkpoint's files only.
2. A contract-data lookup end to end: both lists and the TTL. `wallet/worker.js` does all but the TTL, so it does not know whether an entry's time is over.
3. Hot archive contents of L7, L8 curr and L10, about 740 MB. Their hashes are proven by the list hash, the files were not downloaded.
4. Lookup time on a slower link. Section 4.2 is one run on one machine.
5. Bucket sizes on other days. L0 to L2 were sampled at 51 checkpoints over four days, the larger levels at one.

**Affects transactions and funding**

6. Merging an account after using `(L << 32) + 1` with `minSeqNum = 0` (5.3). Transactions with it work.
7. Whether friendbot funds an address over plain HTTP (6.2).

**Affects confidence in the format**

8. stellar-core 30.1.0 source, which writes the archives. 30.0.0 was read. All formats and hashes matched live data. Against master c4e35bff, the history, bucket, XDR stream and `VerifyLedgerChainWork.cpp` files compared are unchanged, except 7 lines in `BucketManager.cpp` unrelated to hashing. `TransactionFrame.cpp` and `LedgerManagerImpl.cpp` did change and were only searched for sequence and hash changes. The master checkout lacks the `.x` files, so XDR was not compared.
9. Empty-set values (types 2 and 4) and ledgers with no transactions. From source, not seen live.
10. Publish delay beyond two checkpoints, and archive uptime.
11. What a testnet reset does to pinned settings and stored ledger numbers. A reset starts a new chain, so both should be treated as invalid. See [spec/19](19-after-a-testnet-reset.md).
