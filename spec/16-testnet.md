# The token on testnet

What the token in [`token/`](../token/) did there. The `pq` wallet has its transactions in [spec/17](17-pq.md#on-testnet). Other builds of the token, and the contracts that are not used any more, have theirs in [`legacy/TESTNET.md`](../legacy/TESTNET.md).

On 2026-12-24 every transaction and contract on this page was looked up on Stellar's own testnet server. Each exists, in the ledger and with the fee, the outcome and the result that its row says, and each contract has the code it should have. Dates are in UTC. When testnet is reset, all of this is gone.

## The token in `token/`

`token/build.sh && python3 token/testnet.py`, 2026-12-24, [`CCHKLIRNF3ATADR4GUAUQZKDTFGLPGCZVDL3VSH36ZBDDJTSGXLMOMWG`](https://stellar.expert/explorer/testnet/contract/CCHKLIRNF3ATADR4GUAUQZKDTFGLPGCZVDL3VSH36ZBDDJTSGXLMOMWG). The 677 bytes of [`token/token.wat`](../token/token.wat), with the SHA-256 `6b23fa579004ec8dfa68197963b2b8683e430fb89b2e5a4867959db0b8825cb4`. `token/token.c` sends, and proves what came of each: 11 worked and 8 were refused, as they should be.

| | | Stroops | Ledger |
|---|---|---|---|
| the code | worked | 1,647,030 | [6425200](https://stellar.expert/explorer/testnet/tx/0b64d19698fc0d9f974fc1a8a65759f6f60d45cd712e7503dede32aae47c600b) |
| the token, with its admin | worked | 28,718 | [6425202](https://stellar.expert/explorer/testnet/tx/40c95ac14942dbd4848cab0273f816102db0179fc117633bf99c8399228b852b) |
| mint | worked | 18,458 | [6425205](https://stellar.expert/explorer/testnet/tx/2608e768fa2f2c3d66a0bfa0d42697c5aca8321c440a6c7f92bf8a3848112229) |
| a stranger mints | refused | 5,510 | [6425207](https://stellar.expert/explorer/testnet/tx/7cf802733d36ccbaa87d886f91c3e079f9d23938adaaa71b73a060650a6f0ea3) |
| transfer | worked | 19,997 | [6425209](https://stellar.expert/explorer/testnet/tx/e051af527cb0043a289cff29a843758d31bb2641c4b2ff126cbb07d2a75cb5d0) |
| transfer to a muxed account | worked | 7,075 | [6425212](https://stellar.expert/explorer/testnet/tx/bc8b5bd331d967c9355d81cd609966714494a2a4b26ef1cf898388597b41b3f3) |
| transfer to a muxed contract | worked | 19,615 | [6425214](https://stellar.expert/explorer/testnet/tx/bc4e0d0f5f90a690f18248ca940ea6946c0142aab16e22296ee53240613891bc) |
| transfer to a contract | worked | 7,032 | [6425217](https://stellar.expert/explorer/testnet/tx/a261766000edf8dd5d93e0a241c63df4237d3c4ee4ff5936a08fd9d9bde1cb97) |
| transfer of too much | refused | 7,049 | [6425220](https://stellar.expert/explorer/testnet/tx/a972e7d9afb6a050b0893aea6b90700bb1076b787d83566057d37c898e83c3ae) |
| a stranger transfers | refused | 7,049 | [6425223](https://stellar.expert/explorer/testnet/tx/a80658451cefc23a5374cae2fb5dbb0f6f0d9ee2230b898dbe3c819c82476adc) |
| mint to a muxed account, which only transfer takes | refused | 5,528 | [6425225](https://stellar.expert/explorer/testnet/tx/de0f581be06876014effb19307280459f55c7255f6986eac1cf62bb4f5321a7f) |
| approve for a minute | worked | 40,840,597 | [6425227](https://stellar.expert/explorer/testnet/tx/96eab71fa52bd71bf561ff15704d786e9ea3c59470b13bbc7f4c81539438a8ea) |
| transfer_from | worked | 23,752 | [6425229](https://stellar.expert/explorer/testnet/tx/6aeb15364295bc3f78e9ed714c8a32ecc80ab1236f34e65fc5a915ca1f9ab55b) |
| a stranger's transfer_from | refused | 10,804 | [6425231](https://stellar.expert/explorer/testnet/tx/07d2cfb6280627974b9c734c6a8d865c2beca1d89b878e75ea16714b009c45ab) |
| transfer_from more than is left | refused | 10,804 | [6425234](https://stellar.expert/explorer/testnet/tx/7ab854b9dd4b5d916201d9f4a28d40bd05f0788a499d13e7cceec34fda0ed784) |
| burn_from | worked | 9,162 | [6425236](https://stellar.expert/explorer/testnet/tx/4cbb59527d913a4071f77db0a7ca885275f1cc7cec9c152714cd5ad6ca178eee) |
| burn | worked | 5,407 | [6425238](https://stellar.expert/explorer/testnet/tx/3d4b2bae0fd6a6e70eda4fee6db08c176901c83594a85acc524731a93a574d50) |
| transfer_from after that minute | refused | 10,804 | [6425243](https://stellar.expert/explorer/testnet/tx/f59b5a2073c8e03be559a10851742d954888f2966c082c2a764af304fb0deacc) |
| approve until a ledger that is over | refused | 8,978 | [6425246](https://stellar.expert/explorer/testnet/tx/14ba5d629e56b843ec88022d6e60880eb35e23981e41bd6bfa0708e329c0dfad) |

At the end the admin had 670, the holder 265, the spender 40, the token itself 10 and the stranger nothing. That was read from the ledger entries on Stellar's server. The contract's instance has nothing stored in it.

- **The first `approve` cost about 4 XLM**, because it gives the code and the instance the longest life there is. See [spec/15](15-tweet-token.md).
- **Not tried here:** values that are not what they should be, and entries that were archived. Those are in [`token/test.py`](../token/test.py), in the test host.
