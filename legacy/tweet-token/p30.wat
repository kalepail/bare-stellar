(module
(import "l" "_" (func $put (param i64 i64 i64) (result i64)))
(import "l" "0" (func $has (param i64 i64) (result i64)))
(import "l" "1" (func $get (param i64 i64) (result i64)))
(import "a" "0" (func $auth (param i64) (result i64)))
(import "x" "3" (func $seq (result i64)))
(import "x" "7" (func $self (result i64)))
(import "a" "2" (func $str (param i64) (result i64)))
(import "v" "_" (func $new (result i64)))
(import "v" "6" (func $push (param i64 i64) (result i64)))
(import "v" "8" (func $front (param i64) (result i64)))
(import "v" "9" (func $back (param i64) (result i64)))
(import "i" "6" (func $box (param i64 i64) (result i64)))
(import "i" "7" (func $lo (param i64) (result i64)))
(import "i" "8" (func $hi (param i64) (result i64)))
(import "l" "2" (func $del (param i64 i64) (result i64)))
(import "l" "8" (func $bump (param i64 i64) (result i64)))
(import "x" "1" (func $event (param i64 i64) (result i64)))
(import "a" "4" (func $base (param i64) (result i64)))
(import "a" "5" (func $mid (param i64) (result i64)))
(import "m" "_" (func $map (result i64)))
(import "m" "0" (func $set (param i64 i64 i64) (result i64)))
(import "b" "j" (func $sym (param i64 i64) (result i64)))

(func (export "name") (export "symbol") (result i64) call $self call $str)
(func (export "decimals") (result i64) i64.const 4)

(func (export "__constructor") (param i64) (result i64)
 i64.const 2 local.get 0 call $addr i64.const 2 call $put)

(func $addr (param i64) (result i64)
 local.get 0 call $str drop local.get 0)
(func $pair (param i64 i64) (result i64)
 call $new local.get 0 call $push local.get 1 call $push)
;; Return a nonnegative raw limb unchanged or fail the frame.
(func $pos (param i64) (result i64)
 local.get 0 local.get 0 i64.const 0 i64.ge_s i64.extend_i32_u i64.div_u)
;; Adapt either i128 representation to a nonnegative I128Object.
(func $norm (param i64) (result i64)
 local.get 0 i64.extend8_s i64.const 11 i64.eq
 if (result i64)
   i64.const 0 local.get 0 call $pos i64.const 8 i64.shr_u call $box
 else
   local.get 0 call $hi call $pos drop local.get 0
 end)
(func $zero (param i64) (result i32)
 local.get 0 call $lo local.get 0 call $hi i64.or i64.eqz)
;; Both address and pair keys hold [amount, inclusive expiry].
(func $read (param i64) (result i64)
 local.get 0 i64.const 2 call $has i32.wrap_i64
 if
   local.get 0 i64.const 2 call $get local.tee 0 call $back call $seq i64.ge_u
   if local.get 0 return end
 end
 i64.const 11 i64.const 0xffffffff00000004 call $pair)
(func $save (param i64 i64 i64) (result i64)
 local.get 1 call $zero if local.get 0 i64.const 2 call $del return end

 local.get 0 local.get 1 local.get 2 call $pair i64.const 2 call $put)
(func (export "balance") (param i64) (result i64)
 local.get 0 call $addr call $read call $front)
(func (export "allowance") (param i64 i64) (result i64)
 i64.const 0x100000000004 i64.const 0x100000000004 call $bump drop

 local.get 0 call $addr local.get 1 call $addr call $pair call $read call $front)
;; delta(k, n, mask=0 for credit, -1 for debit).
(func $delta (param i64 i64 i64) (result i64)
 (local $r i64) (local $x i64) (local $l i64) (local $s i64)
 local.get 0
 local.get 0 call $read local.tee $r call $front call $norm local.tee $x
 call $hi local.get 2 i64.xor
 local.get 1 call $norm local.tee 1 call $hi i64.add
 local.get $x call $lo local.get 2 i64.xor local.tee $l
 local.get 1 call $lo i64.add local.tee $s
 local.get $l i64.lt_u i64.extend_i32_u i64.add
 local.get 2 i64.xor call $pos
 local.get $s local.get 2 i64.xor call $box
 local.get $r call $back call $save)
(func (export "approve") (param i64 i64 i64 i64) (result i64)
 local.get 0 call $auth drop
 local.get 3 i32.wrap_i64 i32.const 4 i32.ne if i64.const 3 return end
 local.get 2 call $norm local.tee 2 call $zero
 local.get 3 call $seq i64.ge_u i32.or i32.eqz if i64.const 3 return end
 local.get 0 local.get 1 call $addr call $pair local.get 2 local.get 3 call $save
 drop
 i64.const 0x26d75df4eea0e local.get 0 call $pair local.get 1 call $push
 local.get 2 local.get 3 call $pair call $event)
;; The direct and delegated entries share the internal debit/credit code.
(func $spend (param i64 i64 i64) (result i64)
 local.get 0 call $auth drop
 local.get 1 local.get 0 call $pair local.get 2 i64.const -1 call $delta)
(func $burn (param i64 i64) (result i64)
 local.get 0 call $addr local.get 1 i64.const -1 call $delta
 drop i64.const 0x9fadf30e local.get 0 call $pair local.get 1 call $event)
(func (export "burn") (param i64 i64) (result i64)
 local.get 0 call $auth drop local.get 0 local.get 1 call $burn)
(func (export "burn_from") (param i64 i64 i64) (result i64)
 local.get 0 local.get 1 local.get 2 call $spend drop
 local.get 1 local.get 2 call $burn)
(func (export "mint") (param i64 i64) (result i64)
 i64.const 2 i64.const 2 call $get call $auth drop
 local.get 0 call $addr local.get 1 i64.const 0 call $delta
 drop i64.const 0xcaecf90e local.get 0 call $pair local.get 1 call $event)
(func $send (param i64 i64 i64 i64) (result i64)
 local.get 0 call $addr local.get 2 i64.const -1 call $delta drop
 local.get 1 call $addr local.get 2 i64.const 0 call $delta
 drop i64.const 0xe779b3e2bab70e local.get 0 call $pair local.get 1 call $push
 local.get 3 call $event)
(func (export "transfer_from") (param i64 i64 i64 i64) (result i64)
 local.get 0 local.get 1 local.get 3 call $spend drop
 local.get 1 local.get 2 local.get 3 local.get 3 call $send)
(func (export "transfer") (param i64 i64 i64) (result i64)
 local.get 0 call $auth drop
 local.get 0 local.get 1 local.get 2 
 local.get 1 i32.wrap_i64 i32.const 78 i32.eq
 if
   local.get 0 local.get 1 call $base local.get 2
   call $map i64.const 0x9b2d3acf90e local.get 2 call $set
   i64.const 4 i64.const 0xb00000004 call $sym local.get 1 call $mid call $set
   call $send return
 end
 local.get 2 call $send)
(memory (export "memory") 1) (data (i32.const 0) "to_muxed_id")

)
