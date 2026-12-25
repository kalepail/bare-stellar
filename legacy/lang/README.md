# Cable

For contracts with state, balances and arithmetic. For the smallest possible ones there is [Wire](WIRE.md).

One pass from source to Soroban wasm, in 641 lines (`legacy/src/lang.c`). `counter.cable` becomes 187 bytes and `token.cable` 753. Legacy: its compiler, `barec`, is not built any more.

```
state count: u32

fn increment() -> u32 {
    count = count + 1
    return count
}
```

## The idea

A Stellar transaction must list every ledger entry it will touch before it runs. Normally a server simulates the call to find out. This language restricts programs until the compiler can tell by reading them:

- State is declared up front.
- A map can only be indexed by one of the function's own parameters.
- `auth` takes one of the function's own address parameters.

So `balance[from]` is allowed and `balance[from + 1]` is not. In exchange, a call needs no server and no guess. `barec` prints the plan it derives:

```
$ barec examples/token.cable token.wasm
fn transfer instance=read write=2[0] write=2[1] auth=0 cpu=1753000
```

`transfer` writes state 2 (`balance`) at parameters 0 and 1, needs parameter 0 to authorize it, and will be allowed 1,753,000 instructions. `legacy/tests/lang.py` checks that the real host never touches anything outside the plan.

## Reference

| | |
|---|---|
| Types | `bool`, `u32`, `amount`, `address`, `symbol` |
| State | `state name: type`, or `state name[type]: type` for a map |
| Functions | `fn name(a: type, ...) -> type { }`, and `init(...) { }`, which runs once at creation |
| Statements | `let x = `, `x = `, `if`, `else`, `while`, `return`, `fail 1`, `auth who`, `emit 'topic', a, b: value` |
| Values | numbers, `true`, `false`, `'symbol'`, `ledger`, `has x`, `amount(n)` |
| Operators | `+ - * / %`, `== != < > <= >=`, `and or not` |

- **Arithmetic never wraps.** Overflow, going below zero and dividing by zero stop the call.
- **Arguments are checked.** The host only promises that an argument is some valid value, so every function starts by checking types.
- **`amount`** is a whole number up to 2^55 - 1. It travels as `i128`, so other Stellar tools can read it. The limit is what fits in one machine word.
- **`and` and `or` together need parentheses.** `a or b and c` is refused, because languages disagree on what it means.
- **`fail`** returns an error and undoes everything the call did.
- **Unwritten numbers and bools read as zero.** Reading an address or symbol that was never written stops the call.
- **`symbol`** is 1 to 9 characters, which is what fits in one machine word.

## Who may call

`auth who` proves that `who` agreed to this call. It does not say that `who` is the right person. For an owner, compare as well:

```
fn mint(by: address, to: address, n: amount) {
    auth by
    if by != admin { fail 1 }
```

Leave out the second line and anyone can mint. The compiler cannot tell that it is missing. It does mark functions that write without asking for any authorization: `barec` prints `anyone-can-write`. For a counter that is fine. For a balance it is not.

## What it cannot do

Call other contracts, extend rent, use larger numbers, text or lists. The compiled module carries no interface description, so other tools cannot list its functions.
