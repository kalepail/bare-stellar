# What the older contracts did on testnet

Other builds of the token, among them the one that was posted, and the contracts in [`legacy/`](README.md). None of them is used any more. The token of today is in [spec/16](../spec/16-testnet.md), and the `pq` wallet in [spec/17](../spec/17-pq.md#on-testnet).

On 2026-12-24 every transaction and contract on this page was looked up on Stellar's own testnet server. Each exists, in the ledger and with the fee, the outcome and the result that its row says, and each contract has the code it should have. Dates are in UTC. When testnet is reset, all of this is gone.

## The posted token with the same client

`token/testnet.py` with the contract that was posted, 2026-12-24, [`CCY27GEWBDO6WIU6UALJIW2EOGGJ72ZKFV3P5BDQUWP2Y5RI7R45F7EI`](https://stellar.expert/explorer/testnet/contract/CCY27GEWBDO6WIU6UALJIW2EOGGJ72ZKFV3P5BDQUWP2Y5RI7R45F7EI). 11 worked and 8 were refused, as they should be. Its code was there already, and paid for.

| | | Stroops | Ledger |
|---|---|---|---|
| the code, and the token with its admin | worked | 5,350 | [6421489](https://stellar.expert/explorer/testnet/tx/ae940600f69165e3fe7228d314d195ff32c6d59b88d80e906576977635298646) |
| the code, and the token with its admin | worked | 21,029 | [6421491](https://stellar.expert/explorer/testnet/tx/d136e3d1c2e78d8610055ec0f2f5c8454a43464f5f07e9e3e62fe7c736e449e4) |
| mint | worked | 11,439 | [6421493](https://stellar.expert/explorer/testnet/tx/aba908aba4ad77898ac3e2aaffac498172ff4984e2aed279140c64cc3fc9c1b4) |
| a stranger mints | refused | 5,206 | [6421497](https://stellar.expert/explorer/testnet/tx/0deb96fa018837ddc434db028e8081cc9648c420baa2e399b136791e11c2e218) |
| transfer | worked | 11,647 | [6421500](https://stellar.expert/explorer/testnet/tx/6bef5b6681e1a1a3393ffd3d606f23aa0aaa616fc4187df174ce09c9e2f3e057) |
| transfer to a muxed account | worked | 5,442 | [6421502](https://stellar.expert/explorer/testnet/tx/863d4abeb3e5a0a3352570ee15b6b57ed0a8fac1da08038b03e680626d90b14d) |
| transfer to a muxed contract | worked | 11,275 | [6421505](https://stellar.expert/explorer/testnet/tx/cf66de9249dd38aeee5691209252983135272651c412b1ca5f3c1c0e012e0a32) |
| transfer to a contract | worked | 5,407 | [6421507](https://stellar.expert/explorer/testnet/tx/a7865221e3ddfd947f94b9a6d7331b0d014c64db941fecd97857276acfb312ca) |
| transfer of too much | refused | 5,415 | [6421509](https://stellar.expert/explorer/testnet/tx/ba6136ea277c5910a694461b893047ffff07ef515e3c12461e8b09e42a33dc23) |
| a stranger transfers | refused | 5,415 | [6421511](https://stellar.expert/explorer/testnet/tx/9af2eb5891929bda71cb81b3bc611f64302d8cb3d8ce3fdeba4413ceec50407f) |
| mint to a muxed account, which only transfer takes | refused | 5,222 | [6421513](https://stellar.expert/explorer/testnet/tx/da8e9d9058425260a4dcc2d2622b8aeb0a57ebf22f2a0167c22915e7450c6875) |
| approve for a minute | worked | 1,697,230 | [6421515](https://stellar.expert/explorer/testnet/tx/56fedfcdfe391fbfcdf94461862d4309e31bc87f747a2168178b4568c518a6eb) |
| transfer_from | worked | 168,222 | [6421517](https://stellar.expert/explorer/testnet/tx/4f9b62b49113e38a7e05ecdbfbd3c41d6b8d28d662d0281b3280786c097e3579) |
| a stranger's transfer_from | refused | 5,641 | [6421519](https://stellar.expert/explorer/testnet/tx/1c4389b246094372a428bf5f67c21355c902088ddfccc0c54064b0e76a6c5ca1) |
| transfer_from more than is left | refused | 5,641 | [6421521](https://stellar.expert/explorer/testnet/tx/72bc2c5c1c60b84b13c3da9038293c0ac3f6eeb9216240227211ace47849fa07) |
| burn_from | worked | 8,098 | [6421525](https://stellar.expert/explorer/testnet/tx/0126a9f88d040b7b95ea73e11db22343be743b4e6fb23c03ad30cc953ae698e0) |
| burn | worked | 5,216 | [6421527](https://stellar.expert/explorer/testnet/tx/56c176066d8ae8f6b9a30afb3ed3506e5a9e7f206d76bcf0f9bdcccc9862dcc8) |
| transfer_from after that minute | refused | 5,641 | [6421531](https://stellar.expert/explorer/testnet/tx/8571ae4b58e2d124f03500c4fd960e00240d827d5b81a32af80e1da35f8fbb4e) |
| approve until a ledger that is over | refused | 5,450 | [6421533](https://stellar.expert/explorer/testnet/tx/a7d2d4cd979e46f0b9b9044353149c2ed38f7eb68c3eac0f8d383f7487316e0f) |

## `token/shared.wat`

`token/testnet.py` with the 686 bytes of [`token/shared.wat`](../token/shared.wat), 2026-12-24, ledgers 6423416 to 6423465, [`CCDLQKI6VGGHJ5WSX56JSB5S64KG4FECV4WKDPN36FJDEMJ3YSADWIXG`](https://stellar.expert/explorer/testnet/contract/CCDLQKI6VGGHJ5WSX56JSB5S64KG4FECV4WKDPN36FJDEMJ3YSADWIXG). The SHA-256 is `d9f8a9e95956dec1081e87e19f018d650dfbfb4d2f5c7dc6cafe365878861474`. The same 19 transactions, 11 worked and 8 refused, and the same balances at the end. The first `approve` cost 42,887,827 stroops. The [large values](../spec/15-tweet-token.md#oversized-storage-finding-december-2026) that it refuses were only tried in the test host.

## The posted token, sent by `bare`

2026-12-24, ledgers 6420699 to 6420779. The 279 characters that were [posted](https://x.com/kalepail/status/2136113908167365118), decoded, uploaded and used: [`CCMV673SDVE3YOZUGWQVYICSXVZCNGDRQFI2PHAOOSTO6JVQ2KZZWYCM`](https://stellar.expert/explorer/testnet/contract/CCMV673SDVE3YOZUGWQVYICSXVZCNGDRQFI2PHAOOSTO6JVQ2KZZWYCM). 36 transactions: 26 worked and 10 were refused, as they should be. Its constructor sets the admin, so nobody can come first. It has no events. One of the holders is a `pq` wallet of the kind in `legacy/`.

| | Result | Fee in stroops | Ledger |
|---|---|---|---|
| upload the 676 bytes | succeeded | 1,662,924 | [6420699](https://stellar.expert/explorer/testnet/tx/7a12f61e92929849c514b9caa4093916a70ab96a6c855ced2ecf910e41873329) |
| create | succeeded | 21,629 | [6420701](https://stellar.expert/explorer/testnet/tx/d2f7c986032e41351c693b38e969713457f3c698107b44465972886df7000a79) |
| pay for 180 days | succeeded | 8,086 | [6420703](https://stellar.expert/explorer/testnet/tx/9aa2c691045c5ba7df278cf4edfd815a0c763f57c3e79f88a5785f520a931860) |
| pay for 180 days | succeeded | 41,329,379 | [6420704](https://stellar.expert/explorer/testnet/tx/1036130e63fbcc6068b7f96185bd45e5428132420019b25720359d28c5b4da1a) |
| mint | succeeded | 166,882 | [6420706](https://stellar.expert/explorer/testnet/tx/e809055ccdc16356c42597c0237077d19ccf75691f03180148a0a27c3805eada) |
| a stranger mints | refused | 6,872 | [6420708](https://stellar.expert/explorer/testnet/tx/2db61855b334b9336fa55dcad27317ea63e903d86451742921cb08d2a249875f) |
| name | succeeded | 6,618 | [6420710](https://stellar.expert/explorer/testnet/tx/0bbde5693f4fac2829ce53c1697a2a26ec601528473a937ba66468b75f147f10) |
| symbol | succeeded | 6,627 | [6420712](https://stellar.expert/explorer/testnet/tx/880047b2cf6cece821414c5ea7de712311e50b0d169779a919e7cb3cc76e7094) |
| decimals | returned 0 | 6,490 | [6420714](https://stellar.expert/explorer/testnet/tx/70cd1755571d2d99ccf84d71ffbb18f01d4617418a7cf1fd20e3bbf33aceee52) |
| transfer | succeeded | 167,091 | [6420716](https://stellar.expert/explorer/testnet/tx/2fe75dd4a247e690cb7ee9d3d48512cfd95a0528915cc29638938aff38d2474f) |
| transfer of too much | refused | 7,081 | [6420718](https://stellar.expert/explorer/testnet/tx/a727010f8011f54da87816bde2d2de08f78892b52327331b30f5cb9ee239196d) |
| a stranger transfers | refused | 7,081 | [6420720](https://stellar.expert/explorer/testnet/tx/91e53bc0ce00d7656c60a4da9ed8d9d63b3fd10c1e3733f0a84f38bbd57984b4) |
| transfer to a number | refused | 6,923 | [6420722](https://stellar.expert/explorer/testnet/tx/e7b58c2bd9c3155789052ae2f30509306e123024cc075c7246a5bca2eac217d1) |
| approve | succeeded | 859,947 | [6420724](https://stellar.expert/explorer/testnet/tx/d5bdc3e4f0309ac406188f5e6e8cf383bef850c336952b517d7c542cc9b9bbe3) |
| transfer_from | succeeded | 169,888 | [6420726](https://stellar.expert/explorer/testnet/tx/059fbe6cea6c3fd3eae05e6e2e1b7a4e13e59b65d98b2b86a4ac5f13503f7718) |
| transfer_from more than is left | refused | 7,307 | [6420728](https://stellar.expert/explorer/testnet/tx/0f5525bcbeb24ea3ee347b2dbca81c4032e23ad04a5094bd9fd02de1fde24fee) |
| a stranger's transfer_from | refused | 7,307 | [6420730](https://stellar.expert/explorer/testnet/tx/d4b7e8cc703725e04b891ab9d8f60a1a10ee0256152d9bf2f2b1b083de851fb9) |
| burn_from | succeeded | 9,736 | [6420732](https://stellar.expert/explorer/testnet/tx/b762466415e5ea9b286a1d434916f2a7248915337e9d56784a4e825a49fe11ad) |
| what is left of the allowance | returned i128:50 | 9,291 | [6420734](https://stellar.expert/explorer/testnet/tx/244e8b8201426def932a884fdd907a209554e94bd94d1883c984c98f703a4540) |
| burn | succeeded | 6,882 | [6420736](https://stellar.expert/explorer/testnet/tx/23946d7413978f40c973e0bbd7a56e9e4cec539796c86c395a083f0563c6fea8) |
| burn of too much | refused | 6,872 | [6420738](https://stellar.expert/explorer/testnet/tx/2bdfed7632be393fb8c9b70a024812dc8df3ec40b3980cd1efcd7800169ae79c) |
| create a pq wallet | succeeded | 3,736 | [6420740](https://stellar.expert/explorer/testnet/tx/84e95585c6c936f531ec21be5411b1a1aa2dba1e24efcdbf80aa7bbd9f96fcee) |
| create a pq wallet | succeeded | 14,850 | [6420741](https://stellar.expert/explorer/testnet/tx/7162241777b93dcfdea9042ee2657a38c659deef357001577c0fc74ce556ad71) |
| transfer to the pq wallet | succeeded | 157,073 | [6420743](https://stellar.expert/explorer/testnet/tx/aaf3c443332d6510cee7c8dcb5ab4a87091f0b07f2ac1dff80a4dd7c5609c4ce) |
| a stranger transfers from the pq wallet | refused | 7,063 | [6420745](https://stellar.expert/explorer/testnet/tx/4a82bf340d68291904231291068effb89d26e8e43aebcf023582a9b03ee94b04) |
| the pq wallet transfers | succeeded | 22,636 | [6420747](https://stellar.expert/explorer/testnet/tx/f651341c32abe4026c221ce1bcd0b9a7e190b53fddfe463b32dc577fdf71b94a) |
| approve until a ledger that is over | refused | 7,116 | [6420752](https://stellar.expert/explorer/testnet/tx/804a8a7d99c42504537f708f89c37aae46a7dcd9ef7e99790f0bf3438680b7bb) |
| approve for a minute | succeeded | 859,954 | [6420754](https://stellar.expert/explorer/testnet/tx/a350211ad6a36f9c17660304ae7ecbeb56193fa9d23b66f36ab1450ab0753490) |
| transfer_from within that minute | succeeded | 169,888 | [6420756](https://stellar.expert/explorer/testnet/tx/ae3bb4da694209b4c8e9215c72cce43908961b92bd44b49fa3d5268d54fe8a3d) |
| transfer_from after it | refused | 7,307 | [6420767](https://stellar.expert/explorer/testnet/tx/d76ad15b94c6ae11faa286ca03638d61d2a7952ba5dcfbdd95340ff7fa405003) |
| the allowance after it | returned i128:0 | 9,453 | [6420769](https://stellar.expert/explorer/testnet/tx/dfc9dde3ab7c99f7200a0f270a76fd2076a9ab457c0a11acab6902e48b640cb1) |
| what the admin has | returned i128:650 | 6,615 | [6420771](https://stellar.expert/explorer/testnet/tx/6d8a01aa98f4d6bfcc92c64b40d3a7f01291f435430dcb75fcd532de8dadadf8) |
| what the holder has | returned i128:263 | 6,615 | [6420773](https://stellar.expert/explorer/testnet/tx/2fcc6d6c638ef1b7c83578b2f1e33ccf70cb52e0739acf48385906f25021f317) |
| what the spender has | returned i128:40 | 6,615 | [6420775](https://stellar.expert/explorer/testnet/tx/846c972eb32c8861af7d1afed171295b4e0ffa35cf6eb7fbc81d363fb7a84300) |
| what the pq wallet has | returned i128:30 | 6,607 | [6420777](https://stellar.expert/explorer/testnet/tx/927b02857d1f44642b76902847cf3e809728e26d01581f1b04b0e2591ac48798) |
| what the stranger has | returned i128:2 | 6,615 | [6420779](https://stellar.expert/explorer/testnet/tx/db8ad51c9c5e36434e1121d65f652d863acb08878d6501a511f8f77311677e30) |

## The tweet-sized tokens

By `legacy/tweet-token/tests/testnet.py`, 2026-12-24, ledgers 6411978 to 6412061. Four of the [other builds](../spec/15-tweet-token.md#other-builds), each uploaded from what the text of its tweet decodes to. 150 transactions: 107 worked and 43 were refused, as they should be. One of the holders of each is a `pq` wallet of the kind in `legacy/`, which received tokens and paid with them.

- **The function that sets the admin has another name in each**: empty in `core`, `_` in `full` as it is packed, `i` in `compact`, and the constructor in `p30`. In `core` and `full` whoever calls it first is the admin. That is a separate transaction, so somebody else can come first.
- **Events** were read from Stellar's RPC server, and their names and order are right for `full`, `compact` and `p30`. `core` has none.
- **Paying for 180 days first** makes the calls after it cheap. Some calls extend the token to the longest there is, and whoever sends the first of those pays for it.
- **Not tried:** muxed destinations in `p30`.

| Token | |
|---|---|
| compact, 908 bytes | [`CBW3YF3FLTTT5ZBST5SGDEGDFSZB3TE5RFZHNNFVSYLQHOGD3ZOY25FH`](https://stellar.expert/explorer/testnet/contract/CBW3YF3FLTTT5ZBST5SGDEGDFSZB3TE5RFZHNNFVSYLQHOGD3ZOY25FH) |
| core, 649 bytes | [`CDCZ6PHVJ7BAC7LF6BKV5QO64E6MNIDJBFAGBOBFASPOSJV3PBZPXX63`](https://stellar.expert/explorer/testnet/contract/CDCZ6PHVJ7BAC7LF6BKV5QO64E6MNIDJBFAGBOBFASPOSJV3PBZPXX63) |
| full, 781 bytes | [`CDWPWH2HDUDE6UWQVOIP6O7D3XJIVMAD4STRMSC3OOVURT3ASQFEP7ZO`](https://stellar.expert/explorer/testnet/contract/CDWPWH2HDUDE6UWQVOIP6O7D3XJIVMAD4STRMSC3OOVURT3ASQFEP7ZO) |
| p30, 1041 bytes | [`CBBGI6F6KHJJSBMLYXPIXU6VCAD7BWYNRZWEUMBRHLFWYRRP577VE3FL`](https://stellar.expert/explorer/testnet/contract/CBBGI6F6KHJJSBMLYXPIXU6VCAD7BWYNRZWEUMBRHLFWYRRP577VE3FL) |

| | Result | Fee in stroops | Ledger |
|---|---|---|---|
| compact: upload the 908 bytes | succeeded | 5,751 | [6411978](https://stellar.expert/explorer/testnet/tx/6dad7de5c522620ec5edf093508421f5c0f52d4cd5858d5301939afbc1d93f75) |
| compact: create | succeeded | 15,992 | [6411980](https://stellar.expert/explorer/testnet/tx/9a9a76a90031fddbd6e3d0ae4340de6d2fb8962b1a53600345c16332eb8f343f) |
| compact: pay for 180 days | succeeded | 8,086 | [6411982](https://stellar.expert/explorer/testnet/tx/aa7665d75d320a3e8413523fe2f1c738631fd3d9665001d107e2c364898c0581) |
| compact: pay for 180 days | succeeded | 255,601 | [6411983](https://stellar.expert/explorer/testnet/tx/f5c0b0b4bf97518acea6aa54a8a35aa2633a7f8606c06ae70c59f682db47ebf5) |
| compact: a stranger tries to become its admin | refused | 6,959 | [6411985](https://stellar.expert/explorer/testnet/tx/314f4d5e075928466a3ec728111cc61d1513c930d3bd325c1ced7ec3e7ebc884) |
| compact: its admin is set | succeeded | 136,969 | [6411987](https://stellar.expert/explorer/testnet/tx/ebaba4c1046bf8241697a690a1522a7914367d4b3d1b7de2a6d4271eef0ac9c9) |
| compact: mint | succeeded | 267,195 | [6411989](https://stellar.expert/explorer/testnet/tx/2f24ff4891224260d9d778a7490ee90901ca84e8bd994ffc8eb20db31bd7b8d8) |
| compact: a stranger mints | refused | 6,872 | [6411991](https://stellar.expert/explorer/testnet/tx/18fb4dca145431f55e312fecddef99ecc16b59659124b99c901c2c3a8f270c7d) |
| compact: name | succeeded | 6,618 | [6411993](https://stellar.expert/explorer/testnet/tx/eefdc13fd4d94d46a9f57acf6d78b5a29834e077d5bd1c60fe2ba08243c15e1a) |
| compact: symbol | succeeded | 6,627 | [6411995](https://stellar.expert/explorer/testnet/tx/5faebb5c01eb65d62200cb9277dce564675367fb1f8751addbde279b634bbce2) |
| compact: decimals | returned 0 | 6,490 | [6411997](https://stellar.expert/explorer/testnet/tx/19ebd65397f1249f3a1758eb121c973d7bd6b0a91e90538cf5e47d16cf2b6d75) |
| compact: transfer | succeeded | 267,520 | [6411999](https://stellar.expert/explorer/testnet/tx/92e3588716074d11862d270c44d8806444e9be6e4d77741ee7ead988838a2e9c) |
| compact: transfer of too much | refused | 7,081 | [6412001](https://stellar.expert/explorer/testnet/tx/c83225420a41316f7393b1d838c75d8191b1b10f56f1a55b064ad6aaaf559b36) |
| compact: a stranger transfers | refused | 7,081 | [6412003](https://stellar.expert/explorer/testnet/tx/b55387c428044618e9aa9977d36337e7ca38a455f3b698fa623c58ec73b679c8) |
| compact: transfer to a number | refused | 6,923 | [6412005](https://stellar.expert/explorer/testnet/tx/e28979f741e9b0cb8a28748b8af4b39a5e064fb413b96798c6b990aa36c49135) |
| compact: approve | succeeded | 457,602 | [6412007](https://stellar.expert/explorer/testnet/tx/e1cb75723882f31d25cd253caa00509bcd10ab02912fdde00faf17e8e2cda408) |
| compact: transfer_from | succeeded | 267,745 | [6412009](https://stellar.expert/explorer/testnet/tx/8f58bab4ba7fdd838395a89f33220494cc9422cb1bfced6cf9f749eac91d03c1) |
| compact: transfer_from more than is left | refused | 7,307 | [6412011](https://stellar.expert/explorer/testnet/tx/7caaffe6801d63013f7f88d32138616e637036f974a05abdbeaa9a5da54be7bf) |
| compact: a stranger's transfer_from | refused | 7,307 | [6412013](https://stellar.expert/explorer/testnet/tx/3afd830cc8fd56e476611b63348b710bf14776d41687a34cf7ec5d0ce372a1bf) |
| compact: burn_from | succeeded | 7,421 | [6412015](https://stellar.expert/explorer/testnet/tx/df743bdff8d845d89fb75cdb569c3c1daf45f7804e9819e82820c56a467d2bac) |
| compact: what is left of the allowance | returned i128:50 | 6,720 | [6412017](https://stellar.expert/explorer/testnet/tx/7886e087f02ea0876664c9ece96db89365ade6c8b7f38f754e484490fcbaf0fd) |
| compact: burn | succeeded | 7,195 | [6412019](https://stellar.expert/explorer/testnet/tx/3c2642c6f9bd0a201eba0c55833a39cfa334f34e8fca351fc6b6abf0a7f9e628) |
| compact: burn of too much | refused | 6,872 | [6412021](https://stellar.expert/explorer/testnet/tx/61915bb73141e41bfa0316619c0a7266efcbdeb32fe22686f4271b3e7b5ef707) |
| compact: create a pq wallet | succeeded | 3,736 | [6412023](https://stellar.expert/explorer/testnet/tx/11d1b23383583da705bbf3e2d23f4a66d812e24a1c285d92f7c27e946fcb35d8) |
| compact: create a pq wallet | succeeded | 14,850 | [6412024](https://stellar.expert/explorer/testnet/tx/f15af3c5a5ff197e715eaaa09dba2f8c2198da2022a08db3a8a2d60a7442913f) |
| compact: transfer to the pq wallet | succeeded | 267,490 | [6412026](https://stellar.expert/explorer/testnet/tx/46978037f92b5fcaa3dd6921467b95d8d52f3b5d5943be54e8231e4e82c89b99) |
| compact: a stranger transfers from the pq wallet | refused | 7,063 | [6412028](https://stellar.expert/explorer/testnet/tx/a567c1428b0e0f169a5e87f26826b7f8e947eb4371a834c492169d67d47b0716) |
| compact: the pq wallet transfers | succeeded | 23,056 | [6412030](https://stellar.expert/explorer/testnet/tx/8d105ca66c4a3316b7b47094348e7fa47e0cc4bfe3a7ae1350d43991ecfadb2b) |
| compact: approve until a ledger that is over | refused | 7,116 | [6412032](https://stellar.expert/explorer/testnet/tx/f4d69a198d9fa8a62edfb03990160c12869b05dd6a18ea3f175da05901e3d25f) |
| compact: approve for a minute | succeeded | 457,598 | [6412034](https://stellar.expert/explorer/testnet/tx/9618c12abae9b7b78b5f98f0d74caf07b3cd91a37a47368ad2146130e1159ac1) |
| compact: transfer_from within that minute | succeeded | 267,743 | [6412036](https://stellar.expert/explorer/testnet/tx/6a4c7007add02a5382a5f24a86cf55f71bbe70bb605bc38bc790800652ca7446) |
| compact: transfer_from after it | refused | 7,307 | [6412049](https://stellar.expert/explorer/testnet/tx/30c5b4823e371d6d86d15db5d11ab6e9c4b973d992f5070f1616d1c065070fa8) |
| compact: the allowance after it | returned i128:0 | 6,720 | [6412051](https://stellar.expert/explorer/testnet/tx/1c7a4a6a58dff94ce28850172cace4b5ed37606017da8735427fe6c33d5de929) |
| compact: what the admin has | returned i128:650 | 6,615 | [6412053](https://stellar.expert/explorer/testnet/tx/c70f012586e017b3a65ac99df0006af650e72234a2236fe814e2c236da4f7a8f) |
| compact: what the holder has | returned i128:263 | 6,615 | [6412055](https://stellar.expert/explorer/testnet/tx/5675fe3a361e5c5957ca73d00985db30bfc5062dbc5c5cab138aa8e570331b5d) |
| compact: what the spender has | returned i128:40 | 6,615 | [6412057](https://stellar.expert/explorer/testnet/tx/2a063da73cf4ad9d329e76f37f24c3b425e0315e9a55365ef5a4773dc5891474) |
| compact: what the pq wallet has | returned i128:30 | 6,607 | [6412059](https://stellar.expert/explorer/testnet/tx/7b0c4c189ab9f7ae4a77afd92993493f219da22ae622dcb6b5c34f258e163505) |
| compact: what the stranger has | returned i128:2 | 6,615 | [6412061](https://stellar.expert/explorer/testnet/tx/b6cb39b649cd216cdc0cd0a67c65957783ac6ab0a3c9adfdfface4c76c1e3ccd) |
| core: upload the 649 bytes | succeeded | 5,013 | [6411978](https://stellar.expert/explorer/testnet/tx/53b01e705f66a19fc58318c909b86dc6cc5048f91e474570804e7af44b98fb90) |
| core: create | succeeded | 15,992 | [6411980](https://stellar.expert/explorer/testnet/tx/d76c218c435c471ea95c9bbb2707ba8fd883e8679b2b03ea741ef505405136ad) |
| core: pay for 180 days | succeeded | 8,086 | [6411982](https://stellar.expert/explorer/testnet/tx/fd4c9c3c2320b9546a2490d11d979c95566d2bc1342b2f1878e83dc05adca57f) |
| core: pay for 180 days | succeeded | 254,308 | [6411983](https://stellar.expert/explorer/testnet/tx/3463bcc1cbe4f0f3bd88b0bee1b7f81321874c94e0d1432ae71a822002ee756d) |
| core: its admin is set | succeeded | 146,777 | [6411985](https://stellar.expert/explorer/testnet/tx/a694fad61967430fff99262a6be097663dee746c045a52707ffbdcb5056b91d4) |
| core: a stranger tries to become its admin | refused | 6,767 | [6411987](https://stellar.expert/explorer/testnet/tx/865c78d3355c4a9a8319c7de0e6997ceed1ade45119bcb78aedb611fca60e963) |
| core: mint | succeeded | 166,882 | [6411989](https://stellar.expert/explorer/testnet/tx/6013f92a7f5bd8551965e4deb0b8982c8c300c1e3eefe2f644b0f66de8f4c9a3) |
| core: a stranger mints | refused | 6,872 | [6411991](https://stellar.expert/explorer/testnet/tx/ca0c990474158c41000cc2c21eb29d443bf6f95cfe910ce39b73ebfede674d2e) |
| core: name | succeeded | 6,618 | [6411993](https://stellar.expert/explorer/testnet/tx/2b9653c96439030110407c1a6fdfb77993e734eaeb882437353a745700097b66) |
| core: symbol | succeeded | 6,627 | [6411995](https://stellar.expert/explorer/testnet/tx/3ef7c34e28a9622e8a7b1104e1fca4032fb89e2585e7503204a6e65c6e1ef16f) |
| core: decimals | returned 0 | 6,490 | [6411997](https://stellar.expert/explorer/testnet/tx/11d742d63d93fc017b95ac7afaa5e0fd622511f8923dada6ebb8e8096596da2e) |
| core: transfer | succeeded | 167,091 | [6411999](https://stellar.expert/explorer/testnet/tx/1276be57de712b657cfc25498fab4e4ee9eaf83853dea235b29a632b539c1c7d) |
| core: transfer of too much | refused | 7,081 | [6412001](https://stellar.expert/explorer/testnet/tx/63545fcf68495631cfe1daccdae39cdfd02bd5b95e084151fda35f6c8b30827f) |
| core: a stranger transfers | refused | 7,081 | [6412003](https://stellar.expert/explorer/testnet/tx/515ca094050eb3c7e017b7f5b79451d9becb150cfc93925f958ee6f6561ccc88) |
| core: transfer to a number | refused | 6,923 | [6412005](https://stellar.expert/explorer/testnet/tx/22867efa2010910e217124754e024ed592df41e25478c6f03a578b97b98b94ab) |
| core: approve | succeeded | 859,997 | [6412007](https://stellar.expert/explorer/testnet/tx/47444d4fe844227b01070bd90d57f770638077c0ec9501f182645a8427c871b9) |
| core: transfer_from | succeeded | 169,887 | [6412009](https://stellar.expert/explorer/testnet/tx/b075ee26a4447c84b009e8fb8926ad5525f6edff975c9466bd78ec78602ebe02) |
| core: transfer_from more than is left | refused | 7,307 | [6412011](https://stellar.expert/explorer/testnet/tx/319d09704f109923e6a8c9bca4f143a75c44b19098a5733208e755552049929f) |
| core: a stranger's transfer_from | refused | 7,307 | [6412013](https://stellar.expert/explorer/testnet/tx/6d8c1ea51ad8115ded3b44f98ea434ab3608f525dedf56064ec1ac40cb9a2b8b) |
| core: burn_from | succeeded | 9,734 | [6412015](https://stellar.expert/explorer/testnet/tx/151acb9694445b2ab6ec2b9fd2800882e24d2097a34f04f3f3e2aa08880267c3) |
| core: what is left of the allowance | returned i128:50 | 9,290 | [6412017](https://stellar.expert/explorer/testnet/tx/db8201d75ef03d5258e99028430d6d56bfdd6d79d93551b6bd5315d470a69d27) |
| core: burn | succeeded | 6,882 | [6412019](https://stellar.expert/explorer/testnet/tx/38b930691bc6ebb52c615e1bb40ec8788a2f4dea3faeb05386bea2bd81d97c0c) |
| core: burn of too much | refused | 6,872 | [6412021](https://stellar.expert/explorer/testnet/tx/8dbcb81a81e41482b8b861cc1c8b335198b272c7a66b84bee95110ab58834e77) |
| core: create a pq wallet | succeeded | 3,736 | [6412023](https://stellar.expert/explorer/testnet/tx/5b5673eb9191daa887e4de8705f96bc3a5b3c70420deeed28a5d84a78c0fdf76) |
| core: create a pq wallet | succeeded | 14,850 | [6412024](https://stellar.expert/explorer/testnet/tx/562edb501fb2ac32daec3d16f352a2f0adcf6d874572e5b28c4f5c45abfbb99d) |
| core: transfer to the pq wallet | succeeded | 157,073 | [6412026](https://stellar.expert/explorer/testnet/tx/e2adb47d95000cb385e0ddf55b9a7a58094efaa1355db1ff103aa452e53a276e) |
| core: a stranger transfers from the pq wallet | refused | 7,063 | [6412028](https://stellar.expert/explorer/testnet/tx/c24aaa4a4566bff6767e775471786dfac34604a888d8fbcdad78b2d7ed8be883) |
| core: the pq wallet transfers | succeeded | 22,636 | [6412030](https://stellar.expert/explorer/testnet/tx/f11f029c3b9d98ecf487c64ee894162257b00f5f2dc2d056ad02b625f785552b) |
| core: approve until a ledger that is over | refused | 7,116 | [6412032](https://stellar.expert/explorer/testnet/tx/f3415bb3554aa8f3972a11372edf3cbd6b02d3980924f88c576eaf5c66f7f034) |
| core: approve for a minute | succeeded | 859,907 | [6412034](https://stellar.expert/explorer/testnet/tx/7cab94df43d636769aede6494c5401ebeb8fcc08559746d3d26f3111f997a4f6) |
| core: transfer_from within that minute | succeeded | 169,887 | [6412036](https://stellar.expert/explorer/testnet/tx/3d3be2bb9e4c8fbadbef78942b903fd7510b20fa43163748ca23bab234f12193) |
| core: transfer_from after it | refused | 7,307 | [6412047](https://stellar.expert/explorer/testnet/tx/d98fd1cbb82a7d28f73c3cb7b19034a21a8cfebb05b5f35f5c35b0254b47da4a) |
| core: the allowance after it | returned i128:0 | 9,449 | [6412049](https://stellar.expert/explorer/testnet/tx/38b73d102e1f7a4e44d295397706c6df3b496cbacd0716266b5cbf4138b18369) |
| core: what the admin has | returned i128:650 | 6,615 | [6412051](https://stellar.expert/explorer/testnet/tx/faa786286e19b2c1e29d87dc0cd7bbeb27a13452a498eec3b7bd101012d772dd) |
| core: what the holder has | returned i128:263 | 6,615 | [6412053](https://stellar.expert/explorer/testnet/tx/6a1a0c14ab76d5d0543e225154e394e7a840154296c93c795e6f9776b66d5f68) |
| core: what the spender has | returned i128:40 | 6,615 | [6412055](https://stellar.expert/explorer/testnet/tx/70abbd198790ff16d9f6019b3fc299033c185a00939242d734937fd66a34ce3d) |
| core: what the pq wallet has | returned i128:30 | 6,607 | [6412057](https://stellar.expert/explorer/testnet/tx/767217b8ccb982dccdc1153c4b1b218a489fec7e2dd73e9d36b6ed792e03791c) |
| core: what the stranger has | returned i128:2 | 6,615 | [6412059](https://stellar.expert/explorer/testnet/tx/6fef3961832a46d98e6c5cbbe501bdaf5126c1dfc3ee7589a83ec412dcae3a4b) |
| full: upload the 781 bytes | succeeded | 5,393 | [6411978](https://stellar.expert/explorer/testnet/tx/df47cc293d94503bd61b2e14daea295579e9cff0be23cbf1c902f1c09af194b1) |
| full: create | succeeded | 15,992 | [6411980](https://stellar.expert/explorer/testnet/tx/98d0cf17f2c5003b39f0cb80ad68cd27f20a49701bc0c55429ddac0f18acdbba) |
| full: pay for 180 days | succeeded | 8,086 | [6411982](https://stellar.expert/explorer/testnet/tx/22c93f12d9d19d3590d3b46211723cc23260f04d68b792a1ec0a0933bf7f7fe4) |
| full: pay for 180 days | succeeded | 254,352 | [6411983](https://stellar.expert/explorer/testnet/tx/18f3205db0bad70389306f77eec09476400f223660a317706b00c88b4747ab02) |
| full: its admin is set | succeeded | 146,795 | [6411985](https://stellar.expert/explorer/testnet/tx/f2d16d4f924f0528f7e35d310c4b098478a57d442e31de7e5bce0a75430ff0b6) |
| full: a stranger tries to become its admin | refused | 6,785 | [6411987](https://stellar.expert/explorer/testnet/tx/a0ee8d760a5e99a092a4485bb906b61e3f410ffd1cb3b2f63a0c63e7afcaf069) |
| full: mint | succeeded | 167,195 | [6411989](https://stellar.expert/explorer/testnet/tx/974e75643da95d69d393fb4eeffe01c3207647610d2dccfab9079d27825de9b5) |
| full: a stranger mints | refused | 6,872 | [6411991](https://stellar.expert/explorer/testnet/tx/6737c3cf1000ba5d7175482db3323e272883cf3798f6e706a525344b92eef31f) |
| full: name | succeeded | 6,618 | [6411993](https://stellar.expert/explorer/testnet/tx/50dd71ddbe46be3a106116a784f95af6992caf4533e7b945a298f57e703e7797) |
| full: symbol | succeeded | 6,627 | [6411995](https://stellar.expert/explorer/testnet/tx/c581b5aefc8e59dbf2e523a3f4e1c319add3e0655a05b9b49f4a52947af1b7d0) |
| full: decimals | returned 0 | 6,490 | [6411997](https://stellar.expert/explorer/testnet/tx/1a68735f9fa408adb2d7bc91ef96c967ef8159a94df22898c7580234df869296) |
| full: transfer | succeeded | 167,521 | [6411999](https://stellar.expert/explorer/testnet/tx/5cfd5e3515de98d441a00d601f00d326c1f56f0123463070e790f696a1eb2489) |
| full: transfer of too much | refused | 7,081 | [6412001](https://stellar.expert/explorer/testnet/tx/1fa4a54e04d80fbe68eab300a61d0b338b157415e2d02048bb0c92ab92e12835) |
| full: a stranger transfers | refused | 7,081 | [6412003](https://stellar.expert/explorer/testnet/tx/d2d2f8334ad138ca5d1655ea2168d30584eeeb450a2704b98d1b7ed3f4337e7e) |
| full: transfer to a number | refused | 6,923 | [6412005](https://stellar.expert/explorer/testnet/tx/004ae78368ee4cf34bc84c2fc93f4925cf6d3a7fed37b7b2ebd15435637281a8) |
| full: approve | succeeded | 860,505 | [6412007](https://stellar.expert/explorer/testnet/tx/c6a3421b21e42cf37fa17b1ebcadb6ac712c3b5d33afad5142442d0b99007c04) |
| full: transfer_from | succeeded | 170,320 | [6412009](https://stellar.expert/explorer/testnet/tx/44d07d0142cf8ca57049eeacba70b5cee289bdd216f56638b800ba531eafd9ff) |
| full: transfer_from more than is left | refused | 7,307 | [6412011](https://stellar.expert/explorer/testnet/tx/0126841934098ee946d1fb7050c5fb6946f5a42803171b11c46ca45b4ee355ad) |
| full: a stranger's transfer_from | refused | 7,307 | [6412013](https://stellar.expert/explorer/testnet/tx/1d2c8335c7fc97745789d7852f2cf570fb9e42486525897549da8e9cb403f72b) |
| full: burn_from | succeeded | 10,054 | [6412015](https://stellar.expert/explorer/testnet/tx/f655e7cd8c251dfa325ff8b0e9a4b0936416cac30cdd61cbf2943fcb96546fa8) |
| full: what is left of the allowance | returned i128:50 | 9,293 | [6412017](https://stellar.expert/explorer/testnet/tx/ba3eb8ab61d97e1c9ae4075f18f3b55854a9746b7687bbecb67b1f4f718f6a0c) |
| full: burn | succeeded | 7,195 | [6412019](https://stellar.expert/explorer/testnet/tx/07aa896687e6f0d2409848736547a0935db9a91d45f417c637b4754275b52486) |
| full: burn of too much | refused | 6,872 | [6412021](https://stellar.expert/explorer/testnet/tx/ee1a87979dd19b9d25dd9bdf836da65718babd8cb22eef27c43427dfae41bec9) |
| full: create a pq wallet | succeeded | 3,736 | [6412023](https://stellar.expert/explorer/testnet/tx/696b37ec11e9093cce3e81e5308247dcce794d7dabdaec56ae59b934ee5b9386) |
| full: create a pq wallet | succeeded | 14,850 | [6412024](https://stellar.expert/explorer/testnet/tx/7acb734ca6b4c02d7652f9e5c15c25039733ce623d8b3cbb4acd3363e78465d7) |
| full: transfer to the pq wallet | succeeded | 157,493 | [6412026](https://stellar.expert/explorer/testnet/tx/46bb90f7f895929eeb258c3b30a32095d6ae404b6419da278455192620fc71b4) |
| full: a stranger transfers from the pq wallet | refused | 7,063 | [6412028](https://stellar.expert/explorer/testnet/tx/709bd3805eb066dc6bb5a211c9496de6c95e46a0ffb4d01c7b14542382ae2f44) |
| full: the pq wallet transfers | succeeded | 23,056 | [6412030](https://stellar.expert/explorer/testnet/tx/fd2d3cc92bc9efd62055fbdecf9acfb76bfa8f2c2e46c3f711d8b0711a748202) |
| full: approve until a ledger that is over | refused | 7,116 | [6412032](https://stellar.expert/explorer/testnet/tx/95195da010b3638bab569382c21ab92171ea33e864a8957519b7c87a9a64315c) |
| full: approve for a minute | succeeded | 860,406 | [6412034](https://stellar.expert/explorer/testnet/tx/16b1a62cb92bcc4d7f01ce56b4ecc8cb5aea075f93b10daeffb6022423eca28d) |
| full: transfer_from within that minute | succeeded | 170,320 | [6412036](https://stellar.expert/explorer/testnet/tx/8a2ffa9c317ea8217e067f13affccd8aa999db5e7ee0565a713bea6c777087a8) |
| full: transfer_from after it | refused | 7,307 | [6412047](https://stellar.expert/explorer/testnet/tx/bb51dbc1d6755de8fe4e6b41230ac9e30d38ffcb00432146b7307dc49ebc52c1) |
| full: the allowance after it | returned i128:0 | 9,465 | [6412049](https://stellar.expert/explorer/testnet/tx/b84578c71f964d8730aa84733fbe562f3dd1b2e1ee50bf7a02f454c027e0876e) |
| full: what the admin has | returned i128:650 | 6,615 | [6412051](https://stellar.expert/explorer/testnet/tx/9eb439ac73ccf0eb858bc1f12c98fb59fcdeefbe62d2158382470e1617349d28) |
| full: what the holder has | returned i128:263 | 6,615 | [6412053](https://stellar.expert/explorer/testnet/tx/782d42acebc48b5bcd9b13bdb0d6c55947f0130ae47e1ddcc42e396dfdaed29a) |
| full: what the spender has | returned i128:40 | 6,615 | [6412055](https://stellar.expert/explorer/testnet/tx/8662a3412c3f134f8fd9f02a15f95a574832f1a43abb9993bc46b3f87aedf293) |
| full: what the pq wallet has | returned i128:30 | 6,607 | [6412057](https://stellar.expert/explorer/testnet/tx/bdfe54f6d9497c00b83754515f2f957255413602f95d1eb869ce823b77fdd808) |
| full: what the stranger has | returned i128:2 | 6,615 | [6412059](https://stellar.expert/explorer/testnet/tx/ae07b761405d81ab21d506ec949078ecf0f90c03e18fc3cbae04dca503facd3c) |
| p30: upload the 1041 bytes | succeeded | 6,141 | [6411978](https://stellar.expert/explorer/testnet/tx/533d55d627a02861491f692502ffb5d7cd292bd8977cb4f9e8f68b033949f759) |
| p30: create | succeeded | 21,240 | [6411980](https://stellar.expert/explorer/testnet/tx/00a17b235f3e6f4dbb259d5c02a192764f0db0fde0afcbd9491d2d5b3e703ab0) |
| p30: pay for 180 days | succeeded | 8,086 | [6411982](https://stellar.expert/explorer/testnet/tx/fa1b116ddf6fbe7a9ffb8e13e6f3cd977fb9431863e2325fecfd67108d78f376) |
| p30: pay for 180 days | succeeded | 380,698 | [6411983](https://stellar.expert/explorer/testnet/tx/d55d4354cbdf3a16e39d918d9b1793c142fe4ad0333d07eaca93a2e19522777c) |
| p30: mint | succeeded | 217,195 | [6411985](https://stellar.expert/explorer/testnet/tx/7abdf49372859b4beb6521d61d842dd1df049ae6a9dfdd71bc5735bec8d9b66f) |
| p30: a stranger mints | refused | 6,872 | [6411987](https://stellar.expert/explorer/testnet/tx/2e8c07a9783f6e65d9b8e92f2251c2897061e17dea8cc0ca5bdddfccced6a902) |
| p30: name | succeeded | 6,618 | [6411989](https://stellar.expert/explorer/testnet/tx/e483020a9c458b65757fba3e5d2d4ca477e6686cc695bf0ec6dd4469b2fb38e6) |
| p30: symbol | succeeded | 6,627 | [6411991](https://stellar.expert/explorer/testnet/tx/9d0f5e60ec7b6b0aa9d6209def9bdaa655ae8e96e86e80ffcebdf2bd0759354b) |
| p30: decimals | returned 0 | 6,490 | [6411993](https://stellar.expert/explorer/testnet/tx/bbf45363e7b93d12e9c21694a862fcf6aeccc20c1c180e97f7e4c930ec04fc0e) |
| p30: transfer | succeeded | 217,521 | [6411995](https://stellar.expert/explorer/testnet/tx/a7e9fb0e381368621db9a4758f31b084e5b6b6c277880234526278412e5abc88) |
| p30: transfer of too much | refused | 7,081 | [6411997](https://stellar.expert/explorer/testnet/tx/1b3d370b2577ced92f5e931d41c59b72365f681d137ece07287c5de0ae49f27c) |
| p30: a stranger transfers | refused | 7,081 | [6411999](https://stellar.expert/explorer/testnet/tx/012ab5d5e552dc97afadf0a3bde7cd07fce21ef03960e3b87d08d573e70d45eb) |
| p30: transfer to a number | refused | 6,923 | [6412001](https://stellar.expert/explorer/testnet/tx/ef7cc8ba89ef1170fd80b4738b550dffda2e231020c245590104b42c69e1f9b3) |
| p30: approve | succeeded | 357,603 | [6412003](https://stellar.expert/explorer/testnet/tx/8b80dc6ff7f1251a4dfc2ce5f333823d4e587b5ef0cdce95179435b903f1a959) |
| p30: transfer_from | succeeded | 217,746 | [6412005](https://stellar.expert/explorer/testnet/tx/40dd3e1b35b0e79c32d9c597ffacbed3838151a990d872f7ce3e7a58af2fbff2) |
| p30: transfer_from more than is left | refused | 7,307 | [6412007](https://stellar.expert/explorer/testnet/tx/4ac912faad0c77f185fbb1136bbe59f2b9b58846bd8bbb8082a870c306d48081) |
| p30: a stranger's transfer_from | refused | 7,307 | [6412009](https://stellar.expert/explorer/testnet/tx/6206271f8f9f7c672adf5eda40b904addb5028bb3afaf85f5b1e56fd815513c3) |
| p30: burn_from | succeeded | 7,421 | [6412011](https://stellar.expert/explorer/testnet/tx/b5f8563236fccf508d3b66f0ed895ef2bf9c40145d4ae85a6bcb7114d539ca41) |
| p30: what is left of the allowance | returned i128:50 | 6,720 | [6412013](https://stellar.expert/explorer/testnet/tx/a68d1cb6498afb965f923e0e0a57a4a81fb4466f9b3d2dd072dced3738e3f31c) |
| p30: burn | succeeded | 7,195 | [6412015](https://stellar.expert/explorer/testnet/tx/58220ab7bc44b008c0bd85d577fbdf144a9bf380a934bb62ad697298d1fcbe75) |
| p30: burn of too much | refused | 6,872 | [6412017](https://stellar.expert/explorer/testnet/tx/3b9e7f24f4fc4d8e948e2d4b0a0e64ab8934209fa1aa4b035a2b8e99b77b9e1c) |
| p30: create a pq wallet | succeeded | 3,736 | [6412019](https://stellar.expert/explorer/testnet/tx/353b01ff0ea28d06aed5a93a3ed29d6a96b90a1e7f6f0106fb373774c2e054f4) |
| p30: create a pq wallet | succeeded | 14,850 | [6412020](https://stellar.expert/explorer/testnet/tx/8dfc2dad5d0f4b7fd56aab9a9dcbd194ffc7ce0b2efe5152d3900443ad223329) |
| p30: transfer to the pq wallet | succeeded | 207,491 | [6412022](https://stellar.expert/explorer/testnet/tx/d217fa718b4c54e69f5d9e0537117152e4bda0ae615e98f0fdcba27aeb2f4b8a) |
| p30: a stranger transfers from the pq wallet | refused | 7,063 | [6412024](https://stellar.expert/explorer/testnet/tx/b5a6ac215827c9bebec8f5e78f9b6cee7067b88f1dfb1e466f8ec53570d2d82f) |
| p30: the pq wallet transfers | succeeded | 23,056 | [6412026](https://stellar.expert/explorer/testnet/tx/9b2748f1bd90c486ea9b861a52941715e0c345b9094ed0a0a5ebf7a3e5a0c79a) |
| p30: approve until a ledger that is over | refused | 7,116 | [6412032](https://stellar.expert/explorer/testnet/tx/b0043aa8f90fdddf299b27618a7ef722ef2da8640301ca3f98af07a9ec337f1d) |
| p30: approve for a minute | succeeded | 357,600 | [6412034](https://stellar.expert/explorer/testnet/tx/6bfec72fb80ebfc6a666d064811d166642e02ad3415c65b27144ca5d7a236aa1) |
| p30: transfer_from within that minute | succeeded | 217,744 | [6412036](https://stellar.expert/explorer/testnet/tx/b31bce29b868281f54dd4cdac09f1d034f1563ab9aaa14677c70a8522a13b624) |
| p30: transfer_from after it | refused | 7,307 | [6412047](https://stellar.expert/explorer/testnet/tx/16f8cc80298a65810845a5bd48332bae3cf59a3b5643067704d1cc7d24c8a2a7) |
| p30: the allowance after it | returned i128:0 | 6,720 | [6412049](https://stellar.expert/explorer/testnet/tx/aae8dda239ca31b7d89cc5c91858687c6022a06722b88072c89bc3bffa255e6f) |
| p30: what the admin has | returned i128:650 | 6,615 | [6412051](https://stellar.expert/explorer/testnet/tx/4fff4fbcb97c6573ce57dde7c6790b351e3d6b0b21345c14af180b4444d12a36) |
| p30: what the holder has | returned i128:263 | 6,615 | [6412053](https://stellar.expert/explorer/testnet/tx/858822f65ae618c21c2788bdc1c99d23bd179512b1095d65c3000a12a89ca1c2) |
| p30: what the spender has | returned i128:40 | 6,615 | [6412055](https://stellar.expert/explorer/testnet/tx/07b6171e2fb33fb9a06715f1a97ebe5748ae771e6cc0af2f1c3a4bfa64fe78ea) |
| p30: what the pq wallet has | returned i128:30 | 6,607 | [6412057](https://stellar.expert/explorer/testnet/tx/b750b7663e853a14e1356591b33f24552ef37b0d17b06502b841bf1063534c29) |
| p30: what the stranger has | returned i128:2 | 6,615 | [6412059](https://stellar.expert/explorer/testnet/tx/520fd41684a235318771935bd0f516dff9849c66e102495320edc2782c572c0a) |

## The contracts in `legacy/lang/`

By `legacy/tests/testnet.py`, 2026-12-24, ledgers 6411608 to 6411714, sent by `bare`. It covers every contract in `legacy/lang/` that is not in a folder called `legacy` there, on fresh accounts. All are new instances, except the makers of `pq` and `hash` and the compiler, which were there already. Of the 121 transactions 104 worked, and the 17 thefts and overdrafts were refused. `counter.bare` and `token.bare` are `counter.cable` and `token.cable` in `legacy/lang/examples/`.

- **Two accounts sent the same payment from one wallet at the same moment**, from `pq` and from `hash`. It was made once each time: what the wallets have left is right to the stroop. Those four transactions are not in the table, because which of the two wins is chance.
- **The compiler on the ledger** made the same bytes as the one in C (`legacy/src/wire.c`) for all eight contracts it was given.
- **`hash-small`** was signed for by a copy of `bare` with its bytes in place of `hash`'s. `bare` itself does not know it.
- **Not shown here:** rent running out, which takes a week on testnet and is in `legacy/tests/archival.py`. Broken and random contracts, forged signatures and lying validators were tested offline.

### Contracts

| | |
|---|---|
| wallet hash | [`CBJLTMUAKTKMIR5M65O7TCTNBRUGDYUTPH53VI6F6XBMFTQXT3CHXB7T`](https://stellar.expert/explorer/testnet/contract/CBJLTMUAKTKMIR5M65O7TCTNBRUGDYUTPH53VI6F6XBMFTQXT3CHXB7T) |
| maker (small) | [`CCXGPFICDXI6DE346OG56EOLTU4G6FG5YFD5KYMYMCBH5NOORKEME7LZ`](https://stellar.expert/explorer/testnet/contract/CCXGPFICDXI6DE346OG56EOLTU4G6FG5YFD5KYMYMCBH5NOORKEME7LZ) |
| wallet pq | [`CB54Y24W3WSF23VF5BNFUA2Z2QD7NGZVQMXCNAB2353FWRYGPYOE4RL2`](https://stellar.expert/explorer/testnet/contract/CB54Y24W3WSF23VF5BNFUA2Z2QD7NGZVQMXCNAB2353FWRYGPYOE4RL2) |
| counter.bare | [`CD6VD2FDDCEYOOSD4FS3ZWXACOTJ3HXJRCNRC4KOXFU3S3N335CVQDHM`](https://stellar.expert/explorer/testnet/contract/CD6VD2FDDCEYOOSD4FS3ZWXACOTJ3HXJRCNRC4KOXFU3S3N335CVQDHM) |
| coin-strict (coins) | [`CDOPDMUSFS26IKW7JPVXANBDONOMJJYCCNYC4HH4YPAVF6YLDK7MERVW`](https://stellar.expert/explorer/testnet/contract/CDOPDMUSFS26IKW7JPVXANBDONOMJJYCCNYC4HH4YPAVF6YLDK7MERVW) |
| wallet hash-small | [`CCODDWCI53INOPUONHSXEAZKVHZSC6JW3A4MERKHNJVQ3YVPZOVGOU5K`](https://stellar.expert/explorer/testnet/contract/CCODDWCI53INOPUONHSXEAZKVHZSC6JW3A4MERKHNJVQ3YVPZOVGOU5K) |
| token.bare | [`CB5RVFZ4JRTWGRLXKHUBWMPNIMYY277DXO3UHTFAJP6VDJCGWRET6EOJ`](https://stellar.expert/explorer/testnet/contract/CB5RVFZ4JRTWGRLXKHUBWMPNIMYY277DXO3UHTFAJP6VDJCGWRET6EOJ) |
| coin (pq) | [`CCBPKFINUQMOMRXBBZRODSXMEJFWN5VIGE2PXX4TXRUEVEHCXFMUETBX`](https://stellar.expert/explorer/testnet/contract/CCBPKFINUQMOMRXBBZRODSXMEJFWN5VIGE2PXX4TXRUEVEHCXFMUETBX) |
| coin-installed (hash) | [`CDUCLGMJMJX6BNBQBRRNXYJH7MTOGRYXQX5RYPZEKFZBGHYPES3DY5WE`](https://stellar.expert/explorer/testnet/contract/CDUCLGMJMJX6BNBQBRRNXYJH7MTOGRYXQX5RYPZEKFZBGHYPES3DY5WE) |
| coin-checked (coins) | [`CCG2KE3P6LZY2C5WE53LBNCUNYNUBOC546WCADOER6ENV5AWOPAZI7W4`](https://stellar.expert/explorer/testnet/contract/CCG2KE3P6LZY2C5WE53LBNCUNYNUBOC546WCADOER6ENV5AWOPAZI7W4) |
| pool (pq) | [`CCUGRTME3CUL5KA2KBYSLNC4A2QTG2QWXIBPGLZEMP52W4IVU7DO5YHI`](https://stellar.expert/explorer/testnet/contract/CCUGRTME3CUL5KA2KBYSLNC4A2QTG2QWXIBPGLZEMP52W4IVU7DO5YHI) |
| pool-installed (hash) | [`CCQLMBJH2CCXIRLS5DBXJ24UMQP4ZPT74YLK2WR5MRK666YEWV5XB3Q5`](https://stellar.expert/explorer/testnet/contract/CCQLMBJH2CCXIRLS5DBXJ24UMQP4ZPT74YLK2WR5MRK666YEWV5XB3Q5) |
| vault (pq) | [`CCKVKNIP32SQBFUW5G7BLKF5WSH7SY2QV74CCMLAW6BA6LVXTJZYBTSQ`](https://stellar.expert/explorer/testnet/contract/CCKVKNIP32SQBFUW5G7BLKF5WSH7SY2QV74CCMLAW6BA6LVXTJZYBTSQ) |
| batch (pq) | [`CDSM36WUZRULJ6ZWMC6V3HY3Y7UDU3F6MR7TII2ZBU6VURHDWJOWYWYC`](https://stellar.expert/explorer/testnet/contract/CDSM36WUZRULJ6ZWMC6V3HY3Y7UDU3F6MR7TII2ZBU6VURHDWJOWYWYC) |
| bank (hash) | [`CA5BKBG5Z5SQURX2WIYUM75JDXJTG2YR27FBUFMI4CS4YZWJZPEPLPTA`](https://stellar.expert/explorer/testnet/contract/CA5BKBG5Z5SQURX2WIYUM75JDXJTG2YR27FBUFMI4CS4YZWJZPEPLPTA) |
| batch-signed (hash) | [`CDB6J3YL6RAPE56OJM5AVIV2QBITRV7J2JQIDDX65Z3IKGCILOKKUWG4`](https://stellar.expert/explorer/testnet/contract/CDB6J3YL6RAPE56OJM5AVIV2QBITRV7J2JQIDDX65Z3IKGCILOKKUWG4) |
| batch-signed (pq) | [`CCQIYWVSATVNIBZW2I45A7IQKKR42MIAMLXARQVRZKD25KQ2CKREZN32`](https://stellar.expert/explorer/testnet/contract/CCQIYWVSATVNIBZW2I45A7IQKKR42MIAMLXARQVRZKD25KQ2CKREZN32) |
| bank (coins) | [`CBY7UVHMD7Q7NDXZG64VOWPLKSKKY5HA3CHRXE5MMMN72JB7FG3GMRTH`](https://stellar.expert/explorer/testnet/contract/CBY7UVHMD7Q7NDXZG64VOWPLKSKKY5HA3CHRXE5MMMN72JB7FG3GMRTH) |

In brackets: which account of the test created it.

### Transactions

| | Result | Fee in stroops | Ledger |
|---|---|---|---|
| upload maker | succeeded | 3,426 | [6411608](https://stellar.expert/explorer/testnet/tx/200b64951f7b67c81bc5228053efe8b447de6ec4c85713b99ddbdc517da3cc22) |
| the compiler on testnet compiles pq | returned build/pq.wasm | 50,321 | [6411609](https://stellar.expert/explorer/testnet/tx/4424d8516c96d64594e58125beebe846bf8a44d4082eb0e1830da7093d7bf4fe) |
| upload coin-strict | succeeded | 3,772 | [6411609](https://stellar.expert/explorer/testnet/tx/990e38474733f70a2e8a82014ee1e6cc37d1aeda170e2ef37146150782243875) |
| create the hash wallet | succeeded | 6,095 | [6411609](https://stellar.expert/explorer/testnet/tx/f709e1e77a7015812c2445c23fcb1e41c82e28585a7951cfcc783e0d3036d158) |
| create the pq wallet | succeeded | 3,736 | [6411609](https://stellar.expert/explorer/testnet/tx/8bdd239e7ab3a06dd2b8387ecb922e3241843907655f4e9d3f5e507d9ffc3949) |
| launch counter.bare | succeeded | 3,678 | [6411609](https://stellar.expert/explorer/testnet/tx/af1deb7e74952b5996e9a743cd7ad032894ddfaafe529ad2cb105811980e8210) |
| create the hash wallet | succeeded | 14,928 | [6411610](https://stellar.expert/explorer/testnet/tx/325bbef348b730c27a85376f66d150a53a7ef3218e4d01fe32e5d47dba89ffd4) |
| create maker | succeeded | 15,992 | [6411610](https://stellar.expert/explorer/testnet/tx/dd6913e4fab02409388e1fc42083b08c65d52745874de0bfd3d3736ee079ec14) |
| create the pq wallet | succeeded | 14,850 | [6411610](https://stellar.expert/explorer/testnet/tx/ecd00181452218b2f3de74db49335f542673bf839defecec48cc84e1a12f4f6c) |
| launch counter.bare | succeeded | 15,365 | [6411610](https://stellar.expert/explorer/testnet/tx/60a837293723c0d4dd7369fa7182f3a87fed7ca13fb07c57ee00225129f01fe3) |
| create coin-strict | succeeded | 30,685 | [6411611](https://stellar.expert/explorer/testnet/tx/3cdb55ec51c7bff37f03872d5b8815629487c7e19472e9a21bc2a75551d7adbc) |
| the compiler on testnet compiles hash | returned build/hash.wasm | 63,614 | [6411611](https://stellar.expert/explorer/testnet/tx/cbf8af55da70607200ab8728c6c92c56094057abe7572106d7f2fcb455a72a83) |
| counter.bare: the first count | returned 1 | 5,140 | [6411612](https://stellar.expert/explorer/testnet/tx/9916d8826969d61a27360b10d01885a010b5619881e0f62ea02deb179c3c8be3) |
| an account pays hash | succeeded | 101,227 | [6411612](https://stellar.expert/explorer/testnet/tx/068e08bcc890585a46d5cc8573ad11425b86862841480f59090b83465e9ac4d0) |
| an account pays pq | succeeded | 101,227 | [6411612](https://stellar.expert/explorer/testnet/tx/81bb936520b4de1909b10f357e10db7ed1cab13b1cfaff5e96b4becce2de5739) |
| create the small wallet | succeeded | 5,969 | [6411612](https://stellar.expert/explorer/testnet/tx/3b9cf120d7b149a5641dc519cd096afd9c772f5eb807018124c6355470e474e9) |
| coin-strict: a payment | succeeded | 19,286 | [6411613](https://stellar.expert/explorer/testnet/tx/c3666124f6910559d14f135e39fac65fd1d3c1018258eaad64123d6de3706dee) |
| the compiler on testnet compiles maker | returned build/maker.wasm | 48,836 | [6411613](https://stellar.expert/explorer/testnet/tx/594b86309e1f68bc06fee47ef1ab1722beb9c30ab07ebcb4542691dd85b7bbff) |
| create the small wallet | succeeded | 14,928 | [6411613](https://stellar.expert/explorer/testnet/tx/37ad8a97b3ddcbfb2fc413bd47000c1041b0fa2bf304ceb52eea347c34478e36) |
| upload coin | succeeded | 3,748 | [6411614](https://stellar.expert/explorer/testnet/tx/098b17c8e8321036a0ad305a997b9231f5689a56e8b0499e094a940ca2ff1625) |
| upload coin-installed | succeeded | 3,702 | [6411614](https://stellar.expert/explorer/testnet/tx/d3abfa99e0099a4450218e403a24ccf747b753ba704a5e498e39b2f1f3428f24) |
| counter.bare: the second, by another account | returned 2 | 3,195 | [6411614](https://stellar.expert/explorer/testnet/tx/2144388bae032d9375a41046220218057ff2772732d2b725976ea3d108ddf206) |
| the compiler on testnet compiles setup | returned build/setup.wasm | 47,750 | [6411615](https://stellar.expert/explorer/testnet/tx/5b0d38c7fc7dcc85329312cdf6020d8975edfffd0bc40da07bd72e1ec0d798f6) |
| coin-strict: a payment by a stranger | refused | 6,338 | [6411615](https://stellar.expert/explorer/testnet/tx/fc21d31f81929973b6a11738aac8775865d606f1573f36027712fecc3964c03b) |
| upload pool-installed | succeeded | 3,978 | [6411616](https://stellar.expert/explorer/testnet/tx/e808598b5e821f482f36f6bd38c6cec6d8e88f15241ebfb8facf2490b125b84d) |
| an account pays hash-small | succeeded | 101,227 | [6411616](https://stellar.expert/explorer/testnet/tx/14ead680fd87640320dc1446262f8bbd7da13be691673d6a1ca88a36a1275856) |
| upload pool | succeeded | 4,106 | [6411616](https://stellar.expert/explorer/testnet/tx/87cc558ccccb3ace20e344813272d241add836f7f90236ab501e95b3558386d4) |
| launch token.bare | succeeded | 5,313 | [6411616](https://stellar.expert/explorer/testnet/tx/f2d682df96937b960de07f524ab6366e0c98f6ebaff3478bae6f0c00b6d76012) |
| the compiler on testnet compiles examples/coin | returned build/coin.wasm | 50,131 | [6411617](https://stellar.expert/explorer/testnet/tx/1d99f7f43686852eeeb438b6dcad554aceaa39589ba91c42c3ee4ed6ca3249a5) |
| launch token.bare | succeeded | 21,199 | [6411617](https://stellar.expert/explorer/testnet/tx/d5f7793e30bb4f90171728ead9bf5ffe2179e79086cc37a093d4ae43b40f429a) |
| coin-strict: a payment of too much | refused | 6,338 | [6411617](https://stellar.expert/explorer/testnet/tx/21b79d0ffbf4781938dff3579294b7d518840be8cb42fc8b2d065efcc8e3d176) |
| upload bank | succeeded | 4,277 | [6411618](https://stellar.expert/explorer/testnet/tx/a89cc143766641b9d02e5d70927bed795d0e18e70335a4ad6ada672a9011bbcd) |
| upload vault | succeeded | 3,945 | [6411618](https://stellar.expert/explorer/testnet/tx/c330d10ab11270b69f079521a481c7a73bee218f506c4c2d505d1ef5071b28df) |
| hash-small pays | succeeded | 37,729 | [6411618](https://stellar.expert/explorer/testnet/tx/1964e0d0642ab08a9be79d400f4259ad1d7993c56551dbf72de61c0a22f4aeb6) |
| the compiler on testnet compiles examples/vault | returned build/vault.wasm | 51,256 | [6411619](https://stellar.expert/explorer/testnet/tx/c138b42983ebb2a967a0aca5d5680e1797bf533cbad03f6a2a9a0e404e37f7ef) |
| coin-strict: a payment to a number | refused | 6,102 | [6411619](https://stellar.expert/explorer/testnet/tx/4e3db2f2e4dd0973091954d21344bde664cd43fe59d07307d17d43e8fcd1c74e) |
| token.bare: mint | succeeded | 21,433 | [6411619](https://stellar.expert/explorer/testnet/tx/5b24af30b1fe27470b78f884efaf87ff1e06ec37218cc162b979aae9e57f6d25) |
| upload setup | succeeded | 3,461 | [6411620](https://stellar.expert/explorer/testnet/tx/18323f2688ebe376d56666e4990062da478d883120078d95ae6338b51129dca6) |
| upload setup | succeeded | 3,461 | [6411620](https://stellar.expert/explorer/testnet/tx/63876ee9fc3a9e74df599d90c6526e14c71c26659e341027902d3fc59421825f) |
| token.bare: a stranger mints | refused | 5,449 | [6411621](https://stellar.expert/explorer/testnet/tx/541a7b6ce5f8ff900a001974f0a34c883cc05c5dc832ff18edc92f13c89b653d) |
| coin-strict: what is left | returned i128:970 | 4,430 | [6411621](https://stellar.expert/explorer/testnet/tx/4d55e91ec4e825c8e6f7547db6d52a33ff1d693782bd2a820fa1c8f1fe47092d) |
| upload batch-signed | succeeded | 3,611 | [6411622](https://stellar.expert/explorer/testnet/tx/c177bb702427b8b71d4976cb332fe513d112c94d8df008ceadf7708899bcc8ab) |
| upload batch-signed | succeeded | 3,611 | [6411622](https://stellar.expert/explorer/testnet/tx/815517a07ecaa9ab988753fe7f9012276b6cad292b6cf26bb300376897d19682) |
| the compiler on testnet compiles examples/pool | returned build/pool.wasm | 51,697 | [6411622](https://stellar.expert/explorer/testnet/tx/9c53cd02fa6623977305a14dce73b7dde98d0f70719a1bb3940654690d3ac638) |
| coin-strict: what arrived | returned i128:30 | 4,430 | [6411623](https://stellar.expert/explorer/testnet/tx/6c2bfb95e6540efd1e6a5cbe0f4d28d7fe52a9ac10460ac1003a43eaeb8c2e56) |
| token.bare: a payment | succeeded | 19,008 | [6411623](https://stellar.expert/explorer/testnet/tx/feaec87099792a8a252861982878fcaf08bc320c1e360ee464d65976761486db) |
| upload setup-any | succeeded | 3,484 | [6411624](https://stellar.expert/explorer/testnet/tx/d0f78a54fdb6c909e20a3c961a8270b9cbfe244032d1e61789e8b3526db5539c) |
| a stranger tries to take from hash-small | refused | 7,325 | [6411624](https://stellar.expert/explorer/testnet/tx/d83225e75e65b0cb7051f37ae9f6177474f4885e9ab08316d7f6bdbd8d55cce5) |
| upload batch | succeeded | 3,541 | [6411624](https://stellar.expert/explorer/testnet/tx/ce786ed1306ff1502d93bba7cf582bfe4f602010f29a1aae5a28ef83ea4fa1a0) |
| the compiler on testnet compiles examples/batch | returned build/batch.wasm | 48,926 | [6411624](https://stellar.expert/explorer/testnet/tx/095419def2ec63abbf2a611a2095b61df506fdb279e9b9096727c65697c6b263) |
| token.bare: a payment of too much | refused | 5,630 | [6411625](https://stellar.expert/explorer/testnet/tx/5cb93cd06dcbc36d9c879d41237042407d11fba268bbf8decf45570ef1e7f9b6) |
| upload coin-checked | succeeded | 3,784 | [6411625](https://stellar.expert/explorer/testnet/tx/c544f8ef9748bd13d397501e8f7b40c015271ef5cfc45f39cf5d6c35bdefa1c5) |
| create coin | succeeded | 30,685 | [6411626](https://stellar.expert/explorer/testnet/tx/1c76b44ec19e7298d6cf62ae85b8343f3d223cc460737a01ae8d5f71e9f7dca4) |
| what hash-small has left | returned i128:4999000 | 4,491 | [6411626](https://stellar.expert/explorer/testnet/tx/17e499aec717e4b92bd994d0ebe247fdb293a2b001e3948bcf847f7514074db1) |
| create coin-installed through setup-any | succeeded | 31,475 | [6411626](https://stellar.expert/explorer/testnet/tx/6ba158756aaa0b10d252c92f9ef86ed98f8ded15ce6b85a23f8d2661a0509cdf) |
| token.bare: what is left | returned i128:970 | 2,378 | [6411627](https://stellar.expert/explorer/testnet/tx/c0775bb26158c5c0b66a325b3a76e8ef6c0cf4753d724735d8c15d2b0d068402) |
| create coin-checked | succeeded | 30,685 | [6411627](https://stellar.expert/explorer/testnet/tx/e53c7307286f5c6c9a198fa72764166cb49899dccd3caeb438c3e8136468c2c3) |
| upload setup-pool | succeeded | 3,518 | [6411628](https://stellar.expert/explorer/testnet/tx/c1e10bbc55a178343e806d4dce77b8da5da439283c2366f33f3a96008d7e39a8) |
| create pool | succeeded | 37,144 | [6411628](https://stellar.expert/explorer/testnet/tx/af8b2b5d959ecc61dc700fe31d25989d9166f0a4dcc14c6053cd1e5ad85fc0cf) |
| token.bare: what there is | returned i128:1000 | 2,081 | [6411629](https://stellar.expert/explorer/testnet/tx/c2b82d1d783f9f7d7c9ccc03fa88b80a1a3ed5fce6a83e73fb486550a740ef33) |
| coin-checked: a payment | succeeded | 19,286 | [6411629](https://stellar.expert/explorer/testnet/tx/2a85012361b72131bf058767fbf8c52b99d3c689754dd06346c8fd3b55d3c2c3) |
| create pool-installed through setup-pool | succeeded | 37,934 | [6411630](https://stellar.expert/explorer/testnet/tx/122323af60eb583cb17ed469b5ad34d902d1ac5b89907d76b3956b34b624e85b) |
| create vault through setup | succeeded | 21,641 | [6411630](https://stellar.expert/explorer/testnet/tx/0f1abb432722316613e1685f4650bbc4e22764e72ffeecce6fe30dce53796569) |
| coin-checked: a payment by a stranger | refused | 6,338 | [6411631](https://stellar.expert/explorer/testnet/tx/5e792609b64e1258d02b9d617e8e278ec6f469c75e8cb4c8ba1d39657bbc2d80) |
| create batch | succeeded | 15,992 | [6411632](https://stellar.expert/explorer/testnet/tx/cfed0ece1bbc80e57bde38702288f91db2d2295980f03f115aaff2e33935b6d7) |
| create bank through setup | succeeded | 21,641 | [6411632](https://stellar.expert/explorer/testnet/tx/06b6ad3c78d1558fa48ed7fe0cf44e657073ca06fd9789bce00eb9f168dd410a) |
| coin-checked: a payment of too much | refused | 6,338 | [6411633](https://stellar.expert/explorer/testnet/tx/9846e099f930182bc14f7f0fe8b72a0f49c4e03e496695e01591da9cf03a26e6) |
| create batch-signed | succeeded | 15,992 | [6411634](https://stellar.expert/explorer/testnet/tx/d5d50525917d33b6a2a8aae256ca10c2619e5b978b562cb31e1f73ac8fb75517) |
| create batch-signed | succeeded | 15,992 | [6411634](https://stellar.expert/explorer/testnet/tx/186b5191c77e133b0c4f614b1bbe7c9027e47714493b6bdeb8bb519afd411689) |
| coin-checked: a payment to a number | refused | 6,102 | [6411635](https://stellar.expert/explorer/testnet/tx/6e2f4f39b2e4545224f8333cb3d86e6755b7e6b53121a7fa664fcdffb58f74c7) |
| fund both sides of pool with batch | succeeded | 119,158 | [6411636](https://stellar.expert/explorer/testnet/tx/98d9317b36393a52eda1c85dd231df5ad4071161ac03ef80b2d255d475ae8a7f) |
| fund both sides of pool-installed with batch-signed | succeeded | 120,283 | [6411636](https://stellar.expert/explorer/testnet/tx/dca483a5721ba1fdd0d4507201443ec90bde5eebe760d889bd03e9d1c7ee3727) |
| coin-checked: what is left | returned i128:970 | 4,430 | [6411637](https://stellar.expert/explorer/testnet/tx/148a6fe53ce6e9a17437ea8a074abd571d23d524f1df1add6a431c308fa05f5b) |
| hash deposits in bank | succeeded | 146,069 | [6411638](https://stellar.expert/explorer/testnet/tx/7cfeb114f176f5b008aa06a393a8673d6c7df6e94ae5b80859c266f971e026df) |
| pq deposits in vault | succeeded | 131,485 | [6411638](https://stellar.expert/explorer/testnet/tx/567fc51ae85b2e3c5a6d29909a6d9dce10ce6e75f0092adbe8709c11e5b1e28c) |
| coin-checked: what arrived | returned i128:30 | 4,430 | [6411639](https://stellar.expert/explorer/testnet/tx/f0f96bcfca7079e4ab16a6a13591bf2623404352748e421e5de300bc50ea944f) |
| a stranger tries to take pq's deposit | refused | 7,962 | [6411640](https://stellar.expert/explorer/testnet/tx/a8254e52d9debe8353f600ab8c71aab441584a7721e8588bfcc9fc7daf4a757f) |
| a stranger tries to take hash's deposit | refused | 7,962 | [6411640](https://stellar.expert/explorer/testnet/tx/f36f00b46b95f9e564e9dc38d219edff3d66db8df92957bcb82964784037f3c1) |
| upload bank | succeeded | 4,277 | [6411641](https://stellar.expert/explorer/testnet/tx/cd2c9971d8e016edf0801773312c39ae42a057fc5a16ad57024d06f3ed6e365e) |
| hash takes some out of bank, sent by another account | succeeded | 38,567 | [6411642](https://stellar.expert/explorer/testnet/tx/cb1bde454845cb79511b6393085cfdd2d6721914f957da481419dfe20ed15a86) |
| pq takes some out of vault, sent by another account | succeeded | 23,984 | [6411642](https://stellar.expert/explorer/testnet/tx/6f7e83f7fa4548c135e1d6710adce3b2f8f580b5e236090f37875716bffe1082) |
| create bank | succeeded | 30,685 | [6411643](https://stellar.expert/explorer/testnet/tx/be51862df813dc7c4a75714f68b2314e2f381a6b01ffcf1ab2f712b08f6a84f7) |
| bank: a payment | succeeded | 19,286 | [6411645](https://stellar.expert/explorer/testnet/tx/434a6dfc0207651d9ddf2f12feb427c84d3bf9c581ff1d470e83b67bdc0e87c8) |
| bank: a payment by a stranger | refused | 6,338 | [6411647](https://stellar.expert/explorer/testnet/tx/a35963d6b868f667a437092041b3ca64c86013fbb3abb029e6d50e55ce5d5352) |
| pq swaps XLM for coin in pool | succeeded | 38,820 | [6411648](https://stellar.expert/explorer/testnet/tx/d3f7352f996fb3a9ff1a020cc274832e19ca57d69218ab7919f888cf5420b906) |
| bank: a payment of too much | refused | 6,338 | [6411649](https://stellar.expert/explorer/testnet/tx/1ba7aaab6e69d931f77f2619cd4c5c6befc6a77c465d4a8c2e89172a7a3cbee0) |
| hash swaps XLM for coin-installed in pool-installed | succeeded | 53,403 | [6411649](https://stellar.expert/explorer/testnet/tx/d025865bd42ea4cee676f1c6a7fbcec7e29b4690283496979943f8839c2b0802) |
| bank: what is left | returned i128:970 | 4,430 | [6411651](https://stellar.expert/explorer/testnet/tx/9a6599138773b4e3bcaf01eddd8dfa68657e48ddb5d7175814dea2b2157b5eb8) |
| bank: what arrived | returned i128:30 | 4,430 | [6411653](https://stellar.expert/explorer/testnet/tx/662d9a33790917d136e19e74af361d379dafbacde4e4344597cc34fa72ac28d7) |
| pq swaps some back | succeeded | 26,272 | [6411656](https://stellar.expert/explorer/testnet/tx/4d2e3ff6a1068f40dec8edc145bdb9757f1ddcc3776a2bd6ee7523cec02ba7e0) |
| hash swaps some back | succeeded | 40,855 | [6411657](https://stellar.expert/explorer/testnet/tx/8e1b2d8763f36e0a11b6372ca68f9730c5fde7dfbe834404c7fdc01e8e450cab) |
| pool refuses a swap that takes too much | refused | 24,442 | [6411664](https://stellar.expert/explorer/testnet/tx/429606b179d2851b36579daae5cd980f2fa8541c58be3bb2419e761e43799f7a) |
| pool-installed refuses a swap that takes too much | refused | 39,025 | [6411665](https://stellar.expert/explorer/testnet/tx/09f66b894debd7b0cc2a7a3ab988ab37a29bc3531c95294f1273fb72babdc6a6) |
| pq pays two at once with batch-signed | succeeded | 28,676 | [6411672](https://stellar.expert/explorer/testnet/tx/3b9504c3ff713f9dc51b90ac622869c80f4baff0d644a8d0b0e4bc2f68b39c4e) |
| hash pays two at once with batch-signed | succeeded | 43,260 | [6411673](https://stellar.expert/explorer/testnet/tx/5a059479f086ff0120cf07e0b1a4e164bd783b29c353d59a42eac9e4d31c5f41) |
| two accounts pay from hash at once | succeeded | 36,769 | [6411680](https://stellar.expert/explorer/testnet/tx/bb7179d375891cb66b8c151ac58d14c52be07638dceac9dc2a8f07f7f21e3310) |
| two accounts pay from pq at once | succeeded | 22,185 | [6411680](https://stellar.expert/explorer/testnet/tx/e4794a6fbbf47aa148369dec06f1ec8e01c2c1b0a016a9e84ec7efad4a93fd56) |
| two accounts pay from pq at once | succeeded | 22,185 | [6411680](https://stellar.expert/explorer/testnet/tx/0cf956cbdd4183dd2e49fc59973b0b678eaf184c704ee2a941b736e4237c0fc5) |
| two accounts pay from hash at once | succeeded | 36,769 | [6411681](https://stellar.expert/explorer/testnet/tx/5a00099323b6f5610de47117494c0dce85210e12e5c5407c33766a81a7c2d2c1) |
| pq pays an account | succeeded | 22,185 | [6411690](https://stellar.expert/explorer/testnet/tx/2a1042193154fa872b0fb7e85c48676d0dcac1817cefb99e4ecd593d4a7d3909) |
| hash pays an account | succeeded | 36,769 | [6411691](https://stellar.expert/explorer/testnet/tx/2d2d57ad91a6412ea4c87243396159d61017ba57592d3f333252d7dced0086a5) |
| a stranger tries to take from pq | refused | 7,325 | [6411696](https://stellar.expert/explorer/testnet/tx/6cb1b6cb9e0797bc6fcd6975fba3c0e0c5f204d3a7f74f470315ddf5d8a536a4) |
| a stranger tries to take from hash | refused | 7,325 | [6411697](https://stellar.expert/explorer/testnet/tx/ffeb4458136594a39d063b50e60a8aa8a409eb46a429024bbc018d297ebcdfbd) |
| renew pq | succeeded | 10,361 | [6411698](https://stellar.expert/explorer/testnet/tx/0f4f74d8a2e2072a877260b6100b363d336facd285ede2dc9697c3d67be950c4) |
| renew pq | succeeded | 6,523 | [6411699](https://stellar.expert/explorer/testnet/tx/c39d3832dc36d9a3eea6b081a0d33a73848d02653f685fe8b82e79ab6d90e5a5) |
| renew hash | succeeded | 10,361 | [6411699](https://stellar.expert/explorer/testnet/tx/61d50628334d4033aef6f9b330da327a2bf78003905d686d3ff8431c0ac75821) |
| renew hash | succeeded | 4,360 | [6411700](https://stellar.expert/explorer/testnet/tx/04d4ec93a94d5c1f8379f2cf10ffb845adde04ae900a20df64cd027ff05ad03b) |
| a stranger renews vault and the deposit | succeeded | 10,301 | [6411701](https://stellar.expert/explorer/testnet/tx/e22f0c6b41622d2774b2dcd24b6f9e58e15fff75959dcbafce0aab086fdbde69) |
| a stranger renews vault and the deposit | succeeded | 10,086 | [6411702](https://stellar.expert/explorer/testnet/tx/48e7eb2edb9c57f57e44e37965bd92ad644f9bedca7f0df2104c8c370a996371) |
| a stranger renews bank and the deposit | succeeded | 10,301 | [6411703](https://stellar.expert/explorer/testnet/tx/f453a186519732eeddd988a618eae6780063ca881167689d12a701e537aaae44) |
| what pq has left | returned i128:48998683 | 4,491 | [6411704](https://stellar.expert/explorer/testnet/tx/9c2637a132e1d57f4e576842fe3ac1854d487c8dcc605bac62c780372ac72826) |
| a stranger renews bank and the deposit | succeeded | 10,217 | [6411704](https://stellar.expert/explorer/testnet/tx/04e18463f9e826e39ce70d33fd343bb1d9e1b384c55caaf55a199ad726ac4bd5) |
| pq's coin | returned i128:2499978 | 4,413 | [6411706](https://stellar.expert/explorer/testnet/tx/3fd7a1663363c13d7fbdfe026e74e80a9df73cc064f5bee0d7ebd290ed4937c3) |
| what hash has left | returned i128:48998683 | 4,491 | [6411706](https://stellar.expert/explorer/testnet/tx/c4e01aa0eb3252d8a44972ce201c63e062eaa8e8ddd9956848d097779d5008dc) |
| hash's coin-installed | returned i128:2499978 | 4,413 | [6411708](https://stellar.expert/explorer/testnet/tx/aee91e0d5e26b7690a64ae09717224e6f552c2e737d951fe656e6580125c13ea) |
| what pq has in vault | returned i128:400000 | 4,413 | [6411708](https://stellar.expert/explorer/testnet/tx/add2069b70085850df48b5f9dbce31937a4ec1f3bba7ca4ff3d537bbf52d39a4) |
| what pool has in XLM | returned i128:10600000 | 4,491 | [6411710](https://stellar.expert/explorer/testnet/tx/eed653bde65eb8c75e9274cb5dcc5f94715966fa0494b813ebca1b05cf624437) |
| what hash has in bank | returned i128:400000 | 4,413 | [6411710](https://stellar.expert/explorer/testnet/tx/2e2dd012b2ea747f74a6f7a61e1692425b39adbc6013b0b76bad4f5a333657e8) |
| what pool has in coin | returned i128:47500000 | 4,413 | [6411712](https://stellar.expert/explorer/testnet/tx/a987b2d8682acd77d7a342dc4d1c4a898bc3a04157c3c50a102ad5ade7a6cba7) |
| what pool-installed has in XLM | returned i128:10600000 | 4,491 | [6411712](https://stellar.expert/explorer/testnet/tx/2b7af55204d42a2445a1f06ef2ca2a13969c0f228219400aa3a2a980c71c6ce3) |
| what pool-installed has in coin-installed | returned i128:47500000 | 4,413 | [6411714](https://stellar.expert/explorer/testnet/tx/547c245b6425ce0908151d8987e6f9b1abd9139cfe94816c84be2013e67b75e4) |

## Earlier per-entry token

`token/build.sh && python3 token/testnet.py`, 2026-12-24, [`CCHKLIRNF3ATADR4GUAUQZKDTFGLPGCZVDL3VSH36ZBDDJTSGXLMOMWG`](https://stellar.expert/explorer/testnet/contract/CCHKLIRNF3ATADR4GUAUQZKDTFGLPGCZVDL3VSH36ZBDDJTSGXLMOMWG). The 677-byte build tested that day, with the SHA-256 `6b23fa579004ec8dfa68197963b2b8683e430fb89b2e5a4867959db0b8825cb4`. `token/token.c` sends, and proves what came of each: 11 worked and 8 were refused, as they should be.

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

- **The first `approve` cost about 4 XLM**, because it gives the code and the instance the longest life there is. See [spec/15](../spec/15-tweet-token.md).
- **Not tried here:** values that are not what they should be, and entries that were archived. Those are in [`token/test.py`](../token/test.py), in the test host.
