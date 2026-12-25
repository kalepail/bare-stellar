# Per-entry token storage

`token/token.wat` is the 682-byte Protocol 30 contract used by the site. Stock `wat2wasm` produces 682 bytes; standard Brotli at quality 11 and window 16 produces 382 bytes; Base2048 encodes those bytes as 278 weighted X characters. The site verifies the WASM SHA-256 before running it.

The constructor rejects an admin that is not an Address before writing storage. It does not require that address to authorize deployment; the deployer chooses the admin.

The contract uses persistent storage (`StorageType = 1`) for every value:

| Key | Value | Longest account-key XDR size |
|---|---|---:|
| `false` | admin address | 52 bytes |
| address | i128 balance | 88 bytes |
| `{owner: spender}` | approval's last valid ledger | 144 bytes |
| `{{owner: spender}: false}` | remaining allowance | 164 bytes |
| `{{owner: spender}: true}` | zero when selected after expiry | 164 bytes |

The contract instance contains only its code hash and stays the same size as holders and approvals accumulate. The largest tested approval key is below the network's 250-byte ledger-key limit. Each entry is separately limited to 64 KiB. A zero-amount approval can still create an entry, but it cannot fill the shared instance and its caller pays the entry's rent.

Approval expiry is a stored ledger number checked on every allowance read or spend. Extending the entry's TTL cannot revive an expired approval. An archived persistent entry must be restored before it is read; it is never treated as a zero balance. Persistent allowances cost more rent and retain expired entries until archival. The first `approve` pays for the longest life of the code and the instance, about 4 XLM on testnet. Temporary allowances with automatic deletion did not fit within 280 characters in the tested designs.

The token has no SEP-41 events and is a size experiment, not a token for real funds. It has not been deployed on mainnet. A token that keeps everything in its instance can be filled up by anybody, because the network allows 65,536 bytes for one entry: every holder and every approval adds to it, and once it is full, nobody new can get any.

## Checks

```sh
token/build.sh
(cd tests/hostcheck && cargo build --release)
(cd site && npm ci && npm test)
python3 token/test.py
python3 token/testnet.py
```

The native checks include 400 seeded worlds of 45 steps, which are calls and jumps in time, 396 malformed or unauthorized calls, all refused, time advances past archival and approval expiry, the 250-byte key bound, 40 holders plus 40 approvals, and i128 limits. The testnet script creates a new token and exercises its direct transaction client; it spends testnet XLM.
