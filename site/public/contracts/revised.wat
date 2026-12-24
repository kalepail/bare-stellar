;; Revised Protocol 30 Stellar token. published.wat is the exact X post.
;; SEP-41 (11 functions) + mint + CAP-58 __constructor(admin) + CAP-67/CAP-84 MuxedAddress.
;;
;;   wat2wasm token.wat -o token.wasm           686 B, stock WABT
;;   brotli -q 11 -w 16                         384 B, standard RFC 7932
;;   Base2048                                   280 / 280 X characters
;;
;; Declaration order is the binary layout: types, imports, functions, and exports are ordered for the
;; smallest Brotli stream. Reordering changes no behavior or raw byte count, only compression size.
;;
;; Storage (all in contract instance, StorageType = 2):
;;   false (0) -> admin                   Address -> balance
;;   K = {from: spender} -> allowance     {K: K}  -> expiration ledger
;;   void  (2) -> never written non-zero; stands in for an expired allowance key

(module
  ;; 5 distinct Soroban host ABI signatures (0..4 i64 Val params -> i64 Val)
  (type $t0 (func (result i64)))
  (type $t2 (func (param i64 i64) (result i64)))
  (type $t3 (func (param i64 i64 i64) (result i64)))
  (type $t4 (func (param i64 i64 i64 i64) (result i64)))
  (type $t1 (func (param i64) (result i64)))

  ;; 14 Soroban Protocol 30 host imports
  (import "m" "_" (func $mnew (type $t0)))  ;; map_new
  (import "l" "_" (func $put  (type $t3)))  ;; put_contract_data(key, val, storage_type)
  (import "l" "8" (func $bump (type $t2)))  ;; extend_current_contract_instance_and_code_ttl
  (import "l" "1" (func $get  (type $t2)))  ;; get_contract_data
  (import "l" "0" (func $has  (type $t2)))  ;; has_contract_data
  (import "m" "0" (func $mput (type $t3)))  ;; map_put
  (import "a" "0" (func $auth (type $t1)))  ;; require_auth
  (import "a" "2" (func $str  (type $t1)))  ;; address_to_strkey
  (import "a" "4" (func $base (type $t1)))  ;; get_address_from_muxed_address
  (import "i" "8" (func $hi   (type $t1)))  ;; obj_to_i128_hi64
  (import "x" "8" (func $max  (type $t0)))  ;; get_max_live_until_ledger
  (import "i" "7" (func $lo   (type $t1)))  ;; obj_to_i128_lo64
  (import "x" "3" (func $seq  (type $t0)))  ;; get_ledger_sequence
  (import "i" "6" (func $box  (type $t2)))  ;; obj_from_i128_pieces

  ;; Keep instance + code alive, then return K while live or void (2) once expired.
  (func $akey (type $t1) (param $k i64) (result i64)
    (select
      (call $bump (call $max) (call $max))
      (local.get $k)
      (i64.lt_u (call $read (call $pair (local.get $k) (local.get $k))) (call $seq))))

  (func $burn (type $t2) (param $from i64) (param $n i64) (result i64)
    (call $delta (call $auth (local.get $from)) (local.get $from) (local.get $n) (i64.const -1)))

  ;; Debit allowance first, then balance; either failure rolls back the whole call.
  (func $burn_from (type $t3) (param $sp i64) (param $from i64) (param $n i64) (result i64)
    ;; Each result left on the stack feeds the next $delta's unused first argument.
    (call $auth (local.get $sp))
    ;; Reject a malformed balance or allowance key before either storage path is reached.
    (drop (call $str (local.get $from)))
    (call $delta (call $akey (call $pair (local.get $from) (local.get $sp))) (local.get $n) (i64.const -1))
    (call $delta (local.get $from) (local.get $n) (i64.const -1)))

  ;; CAP-58: host runs __constructor once at deploy and never allows a second call.
  (func $init (type $t1) (param $admin i64) (result i64)
    (call $put (i64.const 0) (local.get $admin) (i64.const 2)))

  (func $transfer_from (type $t4) (param $sp i64) (param $from i64) (param $to i64) (param $n i64) (result i64)
    (call $credit (call $burn_from (local.get $sp) (local.get $from) (local.get $n)) (local.get $to) (local.get $n)))

  (func $allowance (type $t2) (param $from i64) (param $sp i64) (result i64)
    (call $read (call $akey (call $pair (local.get $from) (local.get $sp)))))

  ;; Credit a balance. `str` rejects non-Address values, blocking forged Map allowance keys.
  (func $credit (type $t3) (param $u i64) (param $to i64) (param $n i64) (result i64)
    (call $delta (call $str (local.get $to)) (local.get $to) (local.get $n) (i64.const 0)))

  ;; Stored value, or i128 zero (Val = 11) when missing. Also exported as `balance`.
  (func $read (type $t1) (param $k i64) (result i64)
    (i64.const 11)
    (br_if 0 (i64.eqz (call $has (local.get $k) (i64.const 2))))
    (drop)
    (call $get (local.get $k) (i64.const 2)))

  ;; Validate spender before storing it. The published version omitted this and allowed oversized keys.
  ;; Store allowance + expiry, self-debit through $akey/$delta to validate amount & expiry, then restore.
  (func $approve (type $t4) (param $from i64) (param $sp i64) (param $n i64) (param $exp i64) (result i64)
    ;; Leave K on the stack while checking the original spender, then reuse its slot for K.
    (call $pair (local.get $from) (local.get $sp))
    (drop (call $str (local.get $sp)))
    (call $put
      (local.tee $sp)
      (local.get $n)
      (call $delta
        (call $put (local.get $sp) (local.get $n)
          (call $put (call $pair (local.get $sp) (local.get $sp)) (local.get $exp)
            (i64.or (call $auth (local.get $from)) (call $bump (local.get $exp) (call $max)))))
        (call $akey (local.get $sp)) (local.get $n) (i64.const -1))))

  ;; name and symbol: the admin's address as text.
  (func $name (type $t0) (result i64)
    (call $str (call $read (i64.const 0))))

  (func $pair (type $t2) (param $a i64) (param $b i64) (result i64)
    (call $mput (call $mnew) (local.get $a) (local.get $b)))

  (func $decimals (type $t0) (result i64)
    (i64.const 4))  ;; u32(0) as ScVal

  (func $mint (type $t2) (param $to i64) (param $n i64) (result i64)
    (call $credit (call $auth (call $read (i64.const 0))) (local.get $to) (local.get $n)))

  ;; CAP-67/CAP-84: odd tag (77) is plain Address; even tag (78) is MuxedAddress (M... or W...).
  (func $transfer (type $t3) (param $from i64) (param $to i64) (param $n i64) (result i64)
    (call $credit
      (call $burn (local.get $from) (local.get $n))
      (if (result i64) (i64.eqz (i64.ctz (local.get $to)))
        (then (local.get $to))
        (else (call $base (local.get $to))))
      (local.get $n)))

  ;; Convert small i128 (tag 11) to I128Object; other tags pass through (rejected by $hi/$lo).
  (func $norm (type $t1) (param $x i64) (result i64)
    (local.get $x)
    (br_if 0 (i64.ne (i64.const 11) (i64.extend8_s (local.get $x))))
    (call $box
      (i64.shr_s (i64.const 63))
      (i64.shr_s (local.get $x) (i64.const 8))))

  ;; Full 128-bit credit (m=0) and debit (m=-1): ~(~bal + n) = bal - n.
  ;; Negative amount, overdraft, or overflow sets sign bit -> StorageType becomes -1 -> host rollback.
  ;; Save the key on the stack. $u holds the balance, then the low sum. $k is reused for the high result.
  (func $delta (type $t4) (param $u i64) (param $k i64) (param $n i64) (param $m i64) (result i64)
    (local.get $k)
    (call $box
      (local.tee $k
        (i64.xor
          (i64.add
            (i64.add
              (call $hi (local.tee $n (call $norm (local.get $n))))
              (i64.xor (call $hi (local.tee $u (call $norm (call $read (local.get $k))))) (local.get $m)))
            (i64.extend_i32_u
              (i64.lt_u
                (local.tee $u
                  (i64.add
                    (local.tee $k (i64.xor (call $lo (local.get $u)) (local.get $m)))
                    (call $lo (local.get $n))))
                (local.get $k))))
          (local.get $m)))
      (i64.xor (local.get $u) (local.get $m)))
    (i64.or (i64.shr_s (i64.or (call $hi (local.get $n)) (local.get $k)) (i64.const 63)) (i64.const 2))
    (call $put))

  (export "name"          (func $name))
  (export "balance"       (func $read))
  (export "allowance"     (func $allowance))
  (export "__constructor" (func $init))
  (export "burn_from"     (func $burn_from))
  (export "burn"          (func $burn))
  (export "transfer"      (func $transfer))
  (export "transfer_from" (func $transfer_from))
  (export "approve"       (func $approve))
  (export "symbol"        (func $name))
  (export "decimals"      (func $decimals))
  (export "mint"          (func $mint))
  (@custom "contractenvmetav0" "\00\00\00\00\00\00\00\1e\00\00\00\00"))
