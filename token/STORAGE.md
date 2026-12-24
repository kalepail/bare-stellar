# Per-entry token storage

`token/token.wat` is the 677-byte Protocol 30 contract used by the site. Stock `wat2wasm` produces 677 bytes; standard Brotli at quality 11 and window 16 produces 384 bytes; Base2048 encodes those bytes as 280 weighted X characters. The site verifies the WASM SHA-256 before running it.

The contract uses persistent storage (`StorageType = 1`) for every value:

| Key | Value | Longest account-key XDR size |
|---|---|---:|
| `false` | admin address | 52 bytes |
| address | i128 balance | 88 bytes |
| `{owner: spender}` | approval's last valid ledger | 144 bytes |
| `{{owner: spender}: false}` | remaining allowance | 164 bytes |
| `{{owner: spender}: true}` | zero when selected after expiry | 164 bytes |

The contract instance contains only its code hash and stays the same size as holders and approvals accumulate. The largest tested approval key is below the network's 250-byte ledger-key limit. Each entry is separately limited to 64 KiB. A zero-amount approval can still create an entry, but it cannot fill the shared instance and its caller pays the entry's rent.

Approval expiry is a stored ledger number checked on every allowance read or spend. Extending the entry's TTL cannot revive an expired approval. An archived persistent entry must be restored before it is read; it is never treated as a zero balance. Persistent allowances cost more rent and retain expired entries until archival. Temporary allowances with automatic deletion did not fit within 280 characters in the tested designs.

The token has no SEP-41 events and is a size experiment, not a token for real funds. It has not been deployed on mainnet. The [original shared-instance finding](../spec/15-tweet-token.md#oversized-storage-finding-december-2026) and its posted bytes remain available for analysis; the site always starts with this contract's text and links out to the post.

## Checks

```sh
token/build.sh
(cd tests/hostcheck && cargo build --release)
(cd site && npm test)
NODE_PATH=site/node_modules python3 token/test.py size random crafted entries
python3 token/testnet.py
```

The native checks include 400 seeded worlds of 45 calls, 396 malformed or unauthorized calls, time advances past archival and approval expiry, the 250-byte key bound, 40 holders plus 40 approvals, and i128 limits. The testnet script creates a new token and exercises its direct transaction client; it spends testnet XLM.
