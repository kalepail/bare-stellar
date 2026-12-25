# The token on testnet

The current token in [`token/`](../token/) ran on testnet on 2026-12-25 UTC. The client proved each transaction's outcome against Stellar's ledger data; the final balances came from testnet RPC. Older builds are in [`legacy/TESTNET.md`](../legacy/TESTNET.md). Testnet resets can remove these records.

## The token in `token/`

`token/build.sh && python3 token/testnet.py` deployed the 682-byte contract at [`CB7QVK4ON4MXGVIHHUUZAYGWXHE72BE56L5EWS75OCBX5PYEVC5GNORB`](https://stellar.expert/explorer/testnet/contract/CB7QVK4ON4MXGVIHHUUZAYGWXHE72BE56L5EWS75OCBX5PYEVC5GNORB), with WASM SHA-256 `17137c9e176ffe9412cf93b585a1b75865f7ebc7edd804709fc6bff0d6d7a19d`. The run proved 19 transactions: 11 worked and 8 were refused as expected. The native host separately checked malformed constructor arguments; this script used a valid admin.

| Call | Result | Stroops | Ledger |
|---|---|---:|---|
| the code | worked | 1,652,064 | [6429356](https://stellar.expert/explorer/testnet/tx/cf94c03171e414fb8873be61fb7533d5e9ee7153c21a976209b217276a53ac25) |
| the token, with its admin | worked | 28,718 | [6429358](https://stellar.expert/explorer/testnet/tx/3d48638ec64cb12bb2aa4f97337de31e882d22c86a2509ba520339784e6cfdab) |
| mint | worked | 18,458 | [6429361](https://stellar.expert/explorer/testnet/tx/9f0bb3163dcf0c5459ec2782ef23041920ee691d8144976de89d4c43d85cbfd8) |
| a stranger mints | refused | 5,510 | [6429363](https://stellar.expert/explorer/testnet/tx/a44f4cbf57ab83a55bf1f3df857bfaabe7e0e0ee1c72bff30a5ff20ea612afa0) |
| transfer | worked | 19,997 | [6429365](https://stellar.expert/explorer/testnet/tx/ce5d6356e66ab9e6a3972e4ba4f0867b804d57c0558251f2bda0c61b3883f8d4) |
| transfer to a muxed account | worked | 7,075 | [6429367](https://stellar.expert/explorer/testnet/tx/0b96041b3e25deda5292561f82ee2291b2d891b29ce4d45e53148a547d6390e7) |
| transfer to a muxed contract | worked | 19,615 | [6429369](https://stellar.expert/explorer/testnet/tx/31fa2bed704a90820b2f494282f7c06f992b0e606e748d4d8fb0322510f264f0) |
| transfer to a contract | worked | 7,032 | [6429371](https://stellar.expert/explorer/testnet/tx/4cdca4cd7bcd636a9ae261850d5e3a8c05f7ebaa5bab0a03435c84e98fe43d26) |
| transfer of too much | refused | 7,049 | [6429373](https://stellar.expert/explorer/testnet/tx/273dec113441cba82a04cf05449082b4203652fef48d02d0a9c35aa99a3f521c) |
| a stranger transfers | refused | 7,049 | [6429375](https://stellar.expert/explorer/testnet/tx/c80511237884775d646999f0610c335e98f9dde8576ba244b9b70dda3d6019d9) |
| mint to a muxed account, which only transfer takes | refused | 5,528 | [6429378](https://stellar.expert/explorer/testnet/tx/12abd2fb70fe2e685ca9af3b4e4eb9390e61c2ecc9deebbf11e0311f033df9bf) |
| approve for a minute | worked | 40,964,715 | [6429381](https://stellar.expert/explorer/testnet/tx/415fb3832fc1ccc16d0d5e14a60ce54c3d96f7087e08ab65d39b8aaa7105d7af) |
| transfer_from | worked | 23,752 | [6429383](https://stellar.expert/explorer/testnet/tx/3bc5e497fd5a18ede6f20401bd93f2c56c6dff49c7338be52ea9c84789b3c93e) |
| a stranger's transfer_from | refused | 10,804 | [6429385](https://stellar.expert/explorer/testnet/tx/7a60a37252775fd97a3eaee0ebad34512a482315d6751d7e47ec3fdc6a6486d5) |
| transfer_from more than is left | refused | 10,804 | [6429387](https://stellar.expert/explorer/testnet/tx/d154df70c115dcd6668b5bedd59f997a420543fc92539b32fc06e830de390fe5) |
| burn_from | worked | 9,162 | [6429389](https://stellar.expert/explorer/testnet/tx/d5c89d41bbf15c6934a04835c95b147c135394f251908913c0d068c2b20fee42) |
| burn | worked | 5,407 | [6429391](https://stellar.expert/explorer/testnet/tx/61b787e22924cbe234ca80668f5e7a77b316ae4f52a3f7c967eb2e145c12e8c4) |
| transfer_from after that minute | refused | 10,804 | [6429396](https://stellar.expert/explorer/testnet/tx/07f3691f0e6bb2c21c7b028ed9b756fd723d9e099740e9e4c68e633c04c7fef5) |
| approve until a ledger that is over | refused | 8,978 | [6429398](https://stellar.expert/explorer/testnet/tx/13bc3324237fd57538e9835b655eb810ac190956ecb6d5f76b1ae1196cde480b) |

At the end, the admin had 670, the holder 265, the spender 40, the token itself 10 and the stranger nothing. The contract instance has no balances or approvals in it.

The first `approve` cost about 4.1 XLM because it extended the code and instance to their maximum life. Malformed inputs, archival and restoration were tested in the [native host suite](../token/STORAGE.md#checks), not in this testnet run.
