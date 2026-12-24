#!/usr/bin/env python3
"""Generate the Fable token WATs.  usage: gen.py {core|full} [lax] > x.wat"""
import sys
SYMS = "_0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
def sym(s):
    n = 0
    for c in s: n = n * 64 + 1 + SYMS.index(c)
    return n * 256 + 14
def build(events, strict=True):
    imp = [("l","_","put",3),("l","0","has",2),("l","1","get",2),("l","8","bump",2),("x","8","max",0),("x","3","seq",0),
           ("a","0","auth",1),("a","2","str",1)]
    imp += [("v","_","new",0),("v","6","push",2)] if events else [("m","_","new",0),("m","0","mput",3)]
    imp += [("i","6","box",2),("i","7","lo",1),("i","8","hi",1)]
    if events: imp += [("x","1","event",2)]
    o = ["(module"]
    for m,f,n,a in imp:
        o.append(f'(import "{m}" "{f}" (func ${n} (param{" i64"*a}) (result i64)))' if a else f'(import "{m}" "{f}" (func ${n} (result i64)))')
    pair = "call $new local.get 0 call $push local.get 1 call $push" if events else "call $new local.get 0 local.get 1 call $mput"
    typ = "local.get 0 call $auth" + (" local.get 3 i64.extend32_s i64.const 4 i64.xor i64.add" if strict else "")
    o.append(f'''
;; Storage, all in the contract instance:
;;   false -> admin        Address -> balance
;;   K = pair(from, spender) -> allowance amount        pair(K, K) -> its expiration ledger
;;   void  -> always zero: stands in for the amount key of an expired allowance
(func (export "name") (export "symbol") (result i64) i64.const 0 call $read call $str)
(func (export "decimals") (result i64) i64.const 4)
;; One-shot initialiser: the storage type is 2 (instance) only while the admin slot still reads as 11 (unset).
(func (export "") (param i64) (result i64)
  i64.const 0 local.get 0 i64.const 0 call $read i64.const 9 i64.xor call $put)
(func $pair (param i64 i64) (result i64) {pair})
;; Any i128 Val -> I128Object, sign preserved. Other types pass through and fail later in $hi/$lo.
(func $norm (param i64) (result i64)
  local.get 0 local.get 0 i64.extend8_s i64.const 11 i64.ne br_if 0
  i64.const 63 i64.shr_s local.get 0 i64.const 8 i64.shr_s call $box)
;; Stored value, or i128 zero when absent.
(func $read (export "balance") (param i64) (result i64)
  i64.const 11
  local.get 0 i64.const 2 call $has i64.eqz br_if 0
  drop local.get 0 i64.const 2 call $get)
;; Extend instance+code TTL, then return the allowance amount key: K while live, void once expired.
(func $akey (param i64) (result i64)
  call $max call $max call $bump
  local.get 0
  local.get 0 local.get 0 call $pair call $read call $seq i64.lt_u select)
;; delta(_, k, n, mask): mask 0 credits, -1 debits. Fails unless 0 <= n and 0 <= result < 2^127:
;; the sign bit of (result_hi | n_hi) turns the storage type into the invalid 3.
(func $delta (param i64 i64 i64 i64) (result i64)
  local.get 1
  local.get 1 call $read call $norm local.tee 1
  call $hi local.get 3 i64.xor
  local.get 2 call $norm local.tee 2 call $hi i64.add
  local.get 1 call $lo local.get 3 i64.xor local.tee 1
  local.get 2 call $lo i64.add local.tee 0
  local.get 1 i64.lt_u i64.extend_i32_u i64.add
  local.get 3 i64.xor local.tee 1
  local.get 0 local.get 3 i64.xor call $box
  local.get 1 local.get 2 call $hi i64.or i64.const 63 i64.shr_u i64.const 2 i64.or
  call $put)
;; Credit a balance. `to` must be an Address, so a crafted key can never reach an allowance entry.
(func $credit (param i64 i64 i64) (result i64)
  local.get 1 call $str local.get 1 local.get 2 i64.const 0 call $delta)
(func (export "allowance") (param i64 i64) (result i64)
  local.get 0 local.get 1 call $pair call $akey call $read)''')
    appr = f'''  local.get 0 local.get 1 call $pair local.tee 1 local.get 2
  local.get 1 local.get 1 call $pair local.get 3
  local.get 1 local.get 2 {typ} call $put
  call $put
  local.get 1 call $akey local.get 2 i64.const -1 call $delta
  call $put)'''
    if not events:
        o.append(f'''
;; Write amount and expiry, debit the amount back out through $akey, then write the amount again.
;; The debit rejects negative or non-i128 amounts, and a non-zero amount whose expiration is past.
(func (export "approve") (param i64 i64 i64 i64) (result i64)
{appr}
(func $burn (export "burn") (param i64 i64) (result i64)
  local.get 0 call $auth local.get 0 local.get 1 i64.const -1 call $delta)
(func $burn_from (export "burn_from") (param i64 i64 i64) (result i64)
  local.get 0 call $auth
  local.get 1 local.get 0 call $pair call $akey local.get 2 i64.const -1 call $delta
  local.get 1 local.get 2 i64.const -1 call $delta)
(func (export "transfer") (param i64 i64 i64) (result i64)
  local.get 0 local.get 2 call $burn local.get 1 local.get 2 call $credit)
(func (export "transfer_from") (param i64 i64 i64 i64) (result i64)
  local.get 0 local.get 1 local.get 3 call $burn_from local.get 2 local.get 3 call $credit)
(func (export "mint") (param i64 i64) (result i64)
  i64.const 0 call $read call $auth local.get 0 local.get 1 call $credit)
)''')
    else:
        o.append(f'''
;; Events are emitted last, so a call that fails has emitted nothing.
(func (export "approve") (param i64 i64 i64 i64) (result i64)
  i64.const {sym("approve")} local.get 0 call $pair local.get 1 call $push
  local.get 2 local.get 3 call $pair
{appr[:-1]}
  drop call $event)
;; spender signs; debit the allowance
(func $spend (param i64 i64 i64) (result i64)
  local.get 0 call $auth
  local.get 1 local.get 0 call $pair call $akey local.get 2 i64.const -1 call $delta)
;; shared tails (_, ...): the balance moves, then the event
(func $burnt (param i64 i64 i64) (result i64)
  i64.const {sym("burn")} local.get 1 call $pair local.get 2
  local.get 0 local.get 1 local.get 2 i64.const -1 call $delta
  drop call $event)
(func $sent (param i64 i64 i64 i64) (result i64)
  i64.const {sym("transfer")} local.get 1 call $pair local.get 2 call $push local.get 3
  local.get 0 local.get 1 local.get 3 i64.const -1 call $delta
  local.get 2 local.get 3 call $credit
  drop call $event)
(func (export "burn") (param i64 i64) (result i64)
  local.get 0 call $auth local.get 0 local.get 1 call $burnt)
(func (export "burn_from") (param i64 i64 i64) (result i64)
  local.get 0 local.get 1 local.get 2 call $spend local.get 1 local.get 2 call $burnt)
(func (export "transfer") (param i64 i64 i64) (result i64)
  local.get 0 call $auth local.get 0 local.get 1 local.get 2 call $sent)
(func (export "transfer_from") (param i64 i64 i64 i64) (result i64)
  local.get 0 local.get 1 local.get 3 call $spend local.get 1 local.get 2 local.get 3 call $sent)
(func (export "mint") (param i64 i64) (result i64)
  i64.const {sym("mint")} local.get 0 call $pair local.get 1
  i64.const 0 call $read call $auth local.get 0 local.get 1 call $credit
  drop call $event)
)''')
    return "\n".join(o) + "\n"
if __name__ == "__main__":
    print(build(sys.argv[1] == "full", "lax" not in sys.argv), end="")
