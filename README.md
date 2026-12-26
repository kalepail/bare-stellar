# bare-stellar

A post-quantum wallet on Stellar, from raw bytes: a contract of **209 bytes** and a client that talks to validators directly. No RPC, no Horizon, no SDK, no libraries, no C standard library.

It runs on testnet, also [from a web page](https://wallet.stellar.buzz).

```
pq/build.sh                                            # needs clang, and on Linux lld
mkdir -p keys                                          # git ignores it. A key has no other copy
build/pq keygen  keys/me                               # says the account that pays the fees, the key's name, and the wallet
curl "https://friendbot.stellar.org/?addr=G..."        # give that account testnet money
build/pq wallet  keys/me                               # create it
build/pq fund    keys/me 50000000                      # put XLM in, in stroops
build/pq pay     keys/me G... 1000000                  # pay from the wallet, to a G..., C..., M... or W... address
build/pq renew   keys/me 30                            # the wallet, its code and its XLM, for 30 more days, or bring them back

build/pq send    keys/me USDC:G... C... 5000000        # another asset, by its code and issuer, in its smallest unit
build/pq swap    keys/me 500000000 100000000           # 50 XLM for test USDC, at least 10 of it, on Soroswap
build/pq token   keys/me                               # a token of the wallet's own, once: OpenZeppelin's, in coins/
build/pq mint    keys/me 10000000000                   # make 1,000 of it
build/pq send    keys/me own G... 2500000000           # and send 250. Somebody else's token goes by its address

build/pq keygen  keys/spare C...                       # a second key for the same wallet, and its name, X...
build/pq allow   keys/me X...                          # from now on the wallet obeys keys/me and that one
build/pq allow   keys/spare                            # from now on only keys/spare, for example when keys/me is lost
```

Every command that sends something says what came of it, proven, about 12 seconds after sending. It ends with 0 if all worked, 1 if not, 2 if it was not understood, and 3 if the outcome is not known: then look before you repeat it.

| | |
|---|---|
| [`pq/`](pq/) | the wallet: [contract](pq/pq.wat), [the one that creates it](pq/maker.wat), [client](pq/pq.c), and what attacks all three. And [three smaller wallets](pq/examples/), as examples |
| [`coins/`](coins/) | the token that a wallet can make for itself: [OpenZeppelin's](https://docs.openzeppelin.com/stellar-contracts/tokens/fungible/fungible), as their wizard writes it. It follows SEP-41, so explorers show it |
| [`token/`](token/) | an experiment that the wallet does not use: a token in 682 bytes, which fits in one post on X as 278 characters, with its client and tests |
| [`src/`](src/) | what every client needs and what is expensive to get right. Each contract gets a client of its own on top of it, and nothing generic |
| [`wallet/`](wallet/), [`site/`](site/) | the web pages of the two |
| [`spec/`](spec/) | the research: each protocol rule with its source line, and whether it was run or only read |

## The wallet

It obeys ML-DSA-65 keys (FIPS 204), one or several, and stores nothing but the SHA-256 of each. The address follows from the first key, so money can arrive before the wallet exists, and nobody can take its place. A payment costs about 23,000 stroops, or 0.0023 XLM. About half of that is for the size of the signature and the key.

**Keys can be replaced, and the address stays.** Any one of the keys can add others and take others away. So make a second key, keep it somewhere else, and add it before you need it: with only one, a lost key is a lost wallet. A stolen key can also take yours away, so whoever is first wins. This client always keeps the key that signs, so no command can lock a wallet. Each key file has an account of its own that pays the fees, so the second one needs a little XLM too.

It answers through `__check_auth`, the standard way for a contract to hold funds like an account. So it can hold and send any token and be asked from deep inside other contracts. This client sends XLM, every other asset of Stellar's, and tokens made of the contract in `coins/`. Nobody is asked what a payment will touch, so the client has to know how a token keeps its balances. It knows these.

`swap` asks another contract to do something for the wallet: [Soroswap](https://soroswap.finance), which exchanges XLM for Circle's test USDC. The wallet signs one call, which names the one payment that Soroswap may take, so it can take no more. If that would give less than was asked for, nothing happens but the fee. It is only for getting some test USDC: one exchange, one way.

**Everything rests on ML-DSA.** It is young. If it is ever broken, so is this wallet, and there is nothing behind it. [What would be left then](spec/14-quantum.md#is-ml-dsa-alone-enough).

**Ed25519 is still there where Stellar insists on it:** the account that pays the fees, the connection, and the votes of validators. None of them can move what is in the wallet. What else is safe, what is not, and what only Stellar can change: [spec/14](spec/14-quantum.md). How the wallet came to be 209 bytes: [spec/17](spec/17-pq.md).

A contract has to be paid for in advance, and using it does not extend that. A new wallet is paid for about 7 days. When the time runs out it is archived, and nothing is lost: the next payment brings back what it needs, for about 0.01 XLM more, and `renew` brings back the wallet, its code and its XLM, and keeps them. A wallet's XLM is archived after about 30 days without a payment in or out, a token that a wallet made after about 7 days, and a balance of it 7 to 30 days after it last moved. They come back when they are next needed, also a token when some of it is sent or made. `renew` leaves tokens out. 30 days cost a wallet about 0.007 XLM on testnet in December 2026. That is the lowest rate there is, and it can rise when the network stores more. What all wallets share, the code and the contract that creates them, costs about 4 XLM for 30 days, most of it for the token's code, and is paid for until June 2027.

## In a browser

[wallet.stellar.buzz](https://wallet.stellar.buzz) makes a `pq` wallet on testnet, pays from it, swaps XLM for test USDC, makes a token for it and gives it a backup key. It runs the same program as `build/pq`, compiled to WebAssembly: 67 KB, 33 KB to download. The key stays in the browser, which does all of the signing and talks to the validators itself. The page also pays for the wallet: for 180 days soon after it was made, and again when it is opened and less than half of that is left.

| `wallet/` | |
|---|---|
| `public/run.js` | the operating system for the program: files, sockets, clock, randomness |
| `public/app.js`, `index.html`, `style.css` | the page. Each thing it does is one command of `pq` |
| `public/how.html`, `how.js` | [how it works](https://wallet.stellar.buzz/how): the contract as a tweet, its source, and where a payment goes |
| `public/wallets.html` | [all four wallets](https://wallet.stellar.buzz/wallets): every byte, pros and cons, and the contracts to download |
| `worker.js` | what a browser cannot do, or not cheaply: pass bytes to a validator, list which wallets the newest ledgers touched, and look something up in the archive's state files: a balance, or whether an address is a token that `pq` can send. It never sees a key, and keeps only copies of what is public, for up to 30 days |

A payment says Sent after 2 to 12 seconds, as ledgers close every 5, and is usually confirmed 5 to 14 seconds later. Money that comes in usually shows up within 30. Both are proven in the browser from a public file with everything one ledger did, checked back to what the validators signed: `src/store.c`, [spec/18](spec/18-what-a-ledger-did.md). The files are in [Amazon's open data](https://registry.opendata.aws/aws-public-blockchain/), one for each ledger, about 8 seconds after it closed and sometimes 25. Nobody has to trust them.

To notice incoming money the browser would have to download every ledger, 50 KB every 5 seconds. So `worker.js` does that once for everybody and publishes which wallets each of the last 100 ledgers touched. That list is only a hint where to look, and it is the same for all, so the site does not learn who asks. If it left your wallet out, the money would not show up until the archive is asked again. It cannot invent any.

The balance to start from, when a wallet is opened from its key or was left alone for more than 8 minutes, comes from the archive's state files, also if Stellar has archived the XLM. `worker.js` checks those files against their hashes, the browser does not, and the site learns which wallet it is. So the page says that such an amount is according to the archive, and never that it is confirmed. Balances of other tokens always come from there, and are up to 6 minutes old. The page adds what it has sent itself since then, and what it got for a swap, which it proves with `pq moved`. Stellar has no small proof of one balance: checking it means up to 2.4 GB. `worker.js` unpacks files with what Cloudflare's Workers have built in, which is faster than our own code would be.

```
wallet/build.sh                                        # needs LLVM with lld, binaryen and wabt
(cd wallet && wrangler dev)                            # try it here
(cd wallet && wrangler deploy)
```

The tweet is the contract in Brotli and Base2048, 107 characters. After `(cd site && npm ci)`: `wat2wasm pq/pq.wat -o build/pq.wasm && brotli -q 10 -w 16 -o build/pq.br build/pq.wasm && node token/tweet.mjs build/pq.br build/pq.txt`. The build stops when `how.html` names another contract than the current one, or `wallets.html` shows one. It does not compare the tweet.

A backup key is a second key that the wallet obeys, as with `pq allow`. The page shows it once, does not store it, and always leaves the wallet with two keys at most: the one in the browser and the newest backup. So whoever opens the wallet with the backup and makes a new one has turned the lost key off.

It is a demo and only goes forward. A wallet kept in a browser is dropped without a word, and the page starts from the beginning, when the contract is a new one, testnet was cleared, or the page cannot read what it kept.

After a testnet reset, one command sets everything up again: [spec/19](spec/19-after-a-testnet-reset.md).

## The token

It has the ten functions of SEP-41 and `mint`, but sends none of SEP-41's events. Each balance has its own ledger entry, and each approval uses two or three entries. The shared contract instance does not grow with holders or approvals. An approval ends at its ledger number, also when its entries are kept longer. It is a size experiment, not for real money.

Its page is [tweet-token.stellar.buzz](https://tweet-token.stellar.buzz). [How it stores things, and its tests](token/STORAGE.md). [How it became that small](spec/15-tweet-token.md).

## What the protocol requires, and nothing else

| To do this | You need | Where |
|---|---|---|
| Be heard | TCP to a validator, X25519, HKDF, HMAC-SHA256, one Ed25519 certificate | `overlay.c` |
| Be valid | XDR bytes, SHA-256, one Ed25519 signature for the fee | `tx.c` |
| Move the wallet's money | One ML-DSA-65 signature, SHAKE | `mldsa.c` |
| Call a contract | The exact list of ledger entries it will touch. Known here, because each client knows its contract | `pq/pq.c` |
| Know you were included | Signed votes from 2 of 3 pinned validators, and the transaction set they name | `consensus.c`, `client.c` |
| Know what happened | One public file about that ledger, checked by hash back to those votes | `store.c`, `zstd.c` |

## Sequence numbers

A sequence number can be used once per account. That is Stellar's own protection against paying twice: attempts that carry the same number exclude each other. So the client makes sure that attempts which could still be applied do carry the same one, and it stores nothing to do so:

- Ledgers are divided into windows of 8, about 40 seconds. A transaction is valid only inside the window it was made for (`ledgerBounds`), so no clock is involved.
- Its number is the window's own, or one more than the highest the account already used in that window. The client reads that from the last 8 transaction sets.

Kill a payment and run it again, and it signs the very same transaction. Run it on two computers at once, and one payment is made. If something else took the number first, the next one is used.

**Repeating a command within 30 seconds of its last try never does it twice.** If it was already included, you are told so, and in which ledger. After that, a repeated command is a new one.

To pay, send, swap or mint the same again at once, say that you know of the last one: `pq pay … after 6441422`, with the ledger it was included in. That ledger becomes part of the permission's number, so it is one more, and the 30 seconds hold for this command too. The wallet page does this by itself if the last one was in a ledger when the button was pressed. Two devices with the same key don't always know of the same last one, so what is asked for on both can be done twice.

**With wallets the sequence number is not enough**, because what they sign is good without the transaction around it. Anybody who sees it can send it in one of their own. So there the permission's own number does the work: it follows from what is asked for, the window and the owner's secret, and is the same whoever sends it. The client looks for that in the ledger, not only for its own transaction. Once a payment is proven to have worked, the permission is used up and the command is done. Otherwise it waits until the permission has expired, up to 40 seconds.

`pq/seqtest.c` plays 300,000 games of this against an adversary who holds every signed transaction, and as many against one who holds every permission. `pq/liars.c` runs the client itself against one.

## How it is built

- Every file is `#include`d into one unit and built with `-nostdinc`, so importing a header is a compile error.
- `sys.c` is the only file that knows about the operating system. macOS insists on going through its system library, so its functions are declared by hand. Linux uses system calls directly.
- Contracts are written in WebAssembly's own text and assembled by `wat2wasm`. The wallet's address follows from the bytes of both, so they are fixed in `pq.c`, and the test compares.

## Tests

```
./build.sh && build/selftest && build/txvectors && build/overlayvectors && build/prooftest && build/mldsatest && build/storetest
python3 pq/test.py                                     # the wallet in the real contract host, and its client against liars. Then both broken on purpose
python3 pq/attacks.py bytes                            # the wallet and the three examples: who gets in, and is every changed byte noticed?
python3 pq/testnet.py                                  # live
python3 pq/archival.py                                 # a private network, the real Stellar Core, where everything expires: does renew bring it back, and a payment what it needs?
python3 token/test.py                                  # the token against a model, crafted calls, and every byte changed
token/build.sh && python3 token/testnet.py             # live
python3 tests/mldsa.py                                 # ML-DSA against NIST's and Wycheproof's vectors, and OpenSSL
python3 tests/ledgers.py                               # the newest real ledgers of both networks, the decoder against zstd, and what worker.js finds
node tests/page.mjs                                    # the wallet's page: 3,000 made-up wallets, and an archive that is made up as well
python3 tests/timing.py                                # whether the time that signing takes depends on the key
node tests/crosscheck.mjs                              # the other crypto against OpenSSL
(cd tests/hostcheck && cargo build --release)          # the real contract host, needs reference/
tests/hostcheck/probes/run.sh                          # the evidence behind spec/05: what the host accepts and charges
./build.sh linux && tests/linux.sh                     # static Linux builds, run in containers
```

They run on macOS and need clang, Python, Node 22.15 or newer, OpenSSL, `wat2wasm` (wabt), `brotli` and `zstd`. Beyond that:

- `pq/testnet.py` needs the [Stellar CLI](https://github.com/stellar/stellar-cli), to issue an asset and upload the token's code. So does building `coins/`, which nothing here needs.
- `pq/test.py` and `token/test.py` need `tests/hostcheck`.
- `token/test.py` needs `(cd site && npm ci)`, for Base2048.
- `tests/page.mjs` needs `./build.sh` and `wallet/build.sh`.
- `pq/archival.py`, `tests/linux.sh` and `tests/timing.py` need Apple's `container`, or Docker with `RUN` set as they say. The last two also need LLVM with lld, in the folder that `LLVM` names if it is not Homebrew's.

The tests use Node, Rust and Python as independent judges. The product does not. `tests/hostcheck` builds against the host source in `reference/stellar-core`, which is not checked in: `git clone --recurse-submodules -b v30.0.0 https://github.com/stellar/stellar-core reference/stellar-core`.

## Limits

- **Testnet only.**
- **Only tokens it knows:** Stellar's own assets, and tokens made of the contract in `coins/`. Any other contract may keep its balances in its own way, and finding out takes a simulation, which this project does without.
- **`pq` does not say what a wallet has.** `pq moved` proves what came and went in the ledgers of the last minutes, but not what was there before. See [spec/06](spec/06-ledger-state-from-archives.md).
- **Not audited.** `tests/timing.py` finds no timing leak in signing, in what clang makes for a 64-bit ARM. It says what it does not cover.
- Validators' addresses and keys, and the store's folder, are fixed in `src/consensus.c`, and Soroswap's addresses in `pq/pq.c`. A testnet reset changes the folder and Soroswap: [spec/19](spec/19-after-a-testnet-reset.md) says what to do.

## License

[Apache-2.0](LICENSE). The token in `coins/` is OpenZeppelin's, under [the MIT License](coins/LICENSE). Bundled with the web pages, under their own licences: [the packages in `vendor.js`](site/public/vendor.LICENSES.txt) and the fonts of [the wallet's pages](wallet/public/fonts.LICENSES.txt) and [the token's](site/public/fonts.LICENSES.txt). This is an experiment, not audited, and comes without any warranty.
