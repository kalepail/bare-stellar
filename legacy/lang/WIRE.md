# Wire

A language in which every byte of the contract is visible in the source. It has no types and no runtime, no memory unless you ask for it, and it adds nothing you did not write. It compiles itself: `lang/wire/wire.wire` is its compiler, 140 lines, and is itself a contract.

```
use call d _ 3
pub __constructor = call
```

That is a whole contract, and 78 bytes. It pays XLM once. See [spec/12](../spec/12-smallest-contracts.md) for how, and for the others in `lang/wire/`.

```
build/barec lang/wire/pq.wire pq.wasm
```

## Reference

Every value is one 64-bit word, the same words Stellar's host uses. Every line starts with one of these:

| | |
|---|---|
| `use NAME MODULE EXPORT ARITY` | a host function, by its real one-letter names |
| `pub NAME PARAMS = BODY` | a function anyone can call. The name may be `""` |
| `pub NAME = F` | exports `F` itself, with no code |
| `def NAME PARAMS = BODY` | a function for use inside |
| `rec NAME PARAMS = BODY` | the same, and `again ARGS` starts it over |
| `var NAME` | a variable, 0 at the start of every call |
| `let NAME LITERAL` | a constant: a number or a symbol |
| `mem NAME` | 64 KB of memory, all 0 at the start of every call. Stellar wants it to be called `memory` |
| `op NAME HEX ARITY` | raw instructions that take words and leave one, such as `op + 7c 2` |
| `test NAME HEX ARITY` | the same, but they leave a truth value, for `if` |

A body is one expression, or several with `;` between them, of which the last is the result:

| | |
|---|---|
| `f a b` | a call. The number of arguments is known, so it needs no parentheses |
| `if TEST A B` | one or the other |
| `set NAME A;` | changes a variable, never a parameter |
| `( ... )` | groups |
| `7` `7u` `'name` | a plain number, a number as Stellar passes it, a symbol of up to 9 characters |
| `# ...` | a comment |

What each piece costs: using a parameter or calling something 2 bytes, `;` 1, a host function 6, a function 4, exporting 3 and its name, `mem` 9 and its name, and the first function with a given number of parameters 4 plus one for each.

`lang/wire/examples/` has a token, a vault, a pool and a batch, with the reasoning behind each trick written next to it. Three that save the most:

- Stellar's numbers are words with their type in the lowest 8 bits. Adding 1 turns an amount (11) into a 256-bit number (12), and the host's arithmetic for those refuses every other type, every overflow and everything below zero.
- A host function that returns nothing returns a 2. That can be the next argument.
- `op unless 500d00 2` returns early without an `if`.

What saves the most time, from [`hash.wire`](wire/hash.wire), which has 1,800 hashes to do:

- A call inside the contract costs as much as 67 instructions, and a call to the host a little more. So the innermost loop calls nothing but the host.
- Without memory, every piece of data is an object, and joining or cutting one is a call to the host. With `mem` such a loop needs three calls instead of six.
- Loading and storing are instructions like any other: `op at a7310000 1` is the byte at an address, `op step 3c0055 3` stores one.
- Write numbers plainly and let one `op` turn them into Stellar's form. Written out in that form, each takes 7 bytes.

## What it checks

Names, numbers of arguments, tests used only as tests, and that no function, import or variable is left that nothing mentions. The result is a valid module if two things you wrote are right, because it takes your word for them: the instructions in an `op` or `test`, and how many arguments a host function takes. If one is wrong, Stellar refuses the upload.

It does not check what your contract means. Values have no types, so a wrong argument is found by the host function that receives it, or not at all if you do arithmetic on it. For contracts with balances and arithmetic, use [Cable](README.md), which checks both. Wire is for contracts small enough to read as bytes.

A call can only touch what you list by hand when you send it (`bare invoke`), because this compiler does not work it out.

## A compiler on the ledger

`wire.wire` compiles to 3,222 bytes. Given its own source, that contract returns the same 3,222 bytes. It takes 128 million instructions, of the 400 million a transaction may use.

It runs on testnet as [`CBHVVZ347CUTKQ6HMDYJNQJHCBCHOUGGWGFU5KUTP5N53OICGRIFTOV6`](https://stellar.expert/explorer/testnet/contract/CBHVVZ347CUTKQ6HMDYJNQJHCBCHOUGGWGFU5KUTP5N53OICGRIFTOV6). In ledger 6408393 it [compiled itself](https://stellar.expert/explorer/testnet/tx/c819ac090f961d4510ee243296ee2a0492b5f02030fd8273e880c0d5a4c3cafa) there, for 71,434 stroops, and in ledger 6408837 the largest contract here after itself, the [`hash` wallet](https://stellar.expert/explorer/testnet/tx/b7a34ab8626d3702b551fa98add5e6f2f12aaffabbe44e9b53a44d69ad8be5f4), for 40,514. The archive proves what it returned:

```
build/bare result 6408393 ffe0c68f8aeb4e3041bd64fadce4baae39e42d894d68d654ad9acd1634eee996 c819ac090f961d4510ee243296ee2a0492b5f02030fd8273e880c0d5a4c3cafa file:build/wire.wasm
```

There are two compilers because each is good at something. `src/wire.c` explains mistakes with a line number, and was needed once, to compile the other. `wire.wire` needs nothing but Stellar, and just stops at a mistake. It misses some that `wire.c` refuses, and then what it returns can be wrong, so compile with `barec` first. `tests/wire.py` compares them on every contract here and on random programs.

## Tried and dropped: from source to contract in one call

A 171-byte contract took source, had the compiler on the ledger compile it, uploaded the result and created the contract, at an address that stood for the source. It worked on testnet: [6409101](https://stellar.expert/explorer/testnet/tx/f4e47b5df35948a7b6048dbe649c6c3a32b464129c7e6f072a24f4481a12b27e). It is gone because it did nothing for a wallet:

- **It saved nothing.** 665,981 stroops for a new contract, and 665,782 for uploading and creating it directly.
- **It could not create `hash` or `lattice`.** Their salt has to be the key, and its salt was the hash of the source.
- **It trusted more.** The address stood for whatever the compiler on the ledger makes of the source, and that one accepts mistakes that `barec` refuses: with a name defined twice, it takes the second. [`maker`](wire/maker.wire) makes an address stand for the code itself, in 99 bytes and without a compiler.
