;; Stellar token, Protocol 30, with one ledger entry for each balance and two or three for each approval.
;; Twelve exports: ten SEP-41 functions, mint, and the constructor. This small contract emits no SEP-41 events.
;;
;;   wat2wasm token.wat -o token.wasm           682 B, stock WABT
;;   brotli -q 11 -w 16                         382 B, standard RFC 7932
;;   Base2048                                   278 / 280 X characters
;;
;; Every entry is persistent (StorageType 1). None is ever read as missing because its time is over: core restores an archived
;; entry within the transaction (protocol 23), or refuses the transaction. The instance entry holds nothing but the code's hash.
;;
;;   key                            value                              LedgerKey, with G... addresses (core's limit is 250 bytes)
;;   false                          the admin                         52 bytes
;;   Address                        i128, a balance                   88
;;   K = {from: spender}            u32, the approval's last ledger   144
;;   {K: false}                     i128, what is left of it          164
;;   {K: true}                      i128, always 0: stands in for {K: false} once K is over or was never written
;;
;; The end of an approval is a value that is compared, not the entry's time to live: anybody can extend that of any entry.
;; Keys cannot be mixed up. `credit` only takes an Address. In K, either `from` has agreed to `approve`, or the spender to spending,
;; and only an Address can agree. A K has an Address where {K: x} has a Map or a Bool.
;;
;; The constructor checks that its admin is an Address before writing it. Shift counts use the low six bits, so -1 and 63
;; mean the same shift. These equivalent encodings and declaration order compress this version to 278 characters.

(module
  (type $t0 (func (result i64)))
  (type $t4 (func (param i64 i64 i64 i64) (result i64)))
  (type $t2 (func (param i64 i64) (result i64)))
  (type $t1 (func (param i64) (result i64)))
  (type $t3 (func (param i64 i64 i64) (result i64)))

  (import "m" "_" (func $mnew (type $t0)))
  (import "l" "_" (func $put  (type $t3)))
  (import "l" "1" (func $get  (type $t2)))
  (import "m" "0" (func $mput (type $t3)))
  (import "l" "0" (func $has  (type $t2)))
  (import "a" "0" (func $auth (type $t1)))
  (import "l" "8" (func $bump (type $t2)))
  (import "a" "2" (func $str  (type $t1)))
  (import "i" "8" (func $hi   (type $t1)))
  (import "i" "6" (func $box  (type $t2)))
  (import "a" "4" (func $base (type $t1)))
  (import "i" "7" (func $lo   (type $t1)))
  (import "x" "3" (func $seq  (type $t0)))

  ;; Adds $n to the entry $k (m = 0), or takes it away (m = -1): ~(~old + n) = old - n, in 128 bits.
  ;; If $n or the result is negative the storage type becomes -2, which the host refuses, and the whole call is undone.
  ;; The first argument is ignored, so that the Void of the call before has somewhere to go. Its local holds the old amount, then the low sum.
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
    (i64.xor (i64.const 1) (i64.shr_s (i64.or (call $hi (local.get $n)) (local.get $k)) (i64.const -1)))
    (call $put))

  (func $init (type $t1) (param $admin i64) (result i64)
    (drop (call $str (local.get $admin)))
    (call $put (i64.const 0) (local.get $admin) (i64.const 1)))

  (func $burn_from (type $t3) (param $sp i64) (param $from i64) (param $n i64) (result i64)
    (drop (call $str (local.get $from)))
    (call $delta
      (call $delta (call $auth (local.get $sp)) (call $akey (call $pair (local.get $from) (local.get $sp))) (local.get $n) (i64.const -1))
      (local.get $from) (local.get $n) (i64.const -1)))

  (func $burn (type $t2) (param $from i64) (param $n i64) (result i64)
    (call $delta (call $auth (local.get $from)) (local.get $from) (local.get $n) (i64.const -1)))

  (func $mint (type $t2) (param $to i64) (param $n i64) (result i64)
    (call $credit (call $auth (call $read (i64.const 0))) (local.get $to) (local.get $n)))

  (func $allowance (type $t2) (param $from i64) (param $sp i64) (result i64)
    (call $read (call $akey (call $pair (local.get $from) (local.get $sp)))))

  ;; {K: is it over?}  A K that is missing reads as 11, which is less than any ledger.
  (func $akey (type $t1) (param $k i64) (result i64)
    (call $pair (local.get $k) (i64.extend_i32_u (i64.gt_u (call $seq) (call $read (local.get $k))))))

  (func $transfer_from (type $t4) (param $sp i64) (param $from i64) (param $to i64) (param $n i64) (result i64)
    (call $credit (call $burn_from (local.get $sp) (local.get $from) (local.get $n)) (local.get $to) (local.get $n)))

  ;; A muxed address has the tag 78, a plain one 77.
  (func $transfer (type $t3) (param $from i64) (param $to i64) (param $n i64) (result i64)
    (call $credit
      (call $burn (local.get $from) (local.get $n))
      (if (result i64) (i64.eqz (i64.ctz (local.get $to)))
        (then (local.get $to))
        (else (call $base (local.get $to))))
      (local.get $n)))

  ;; A small i128 (tag 11) as an object. Everything else stays what it is, and `hi` refuses it unless it is an i128 object.
  (func $norm (type $t1) (param $x i64) (result i64)
    (local.get $x)
    (br_if 0 (i64.ne (i64.extend8_s (local.get $x)) (i64.const 11)))
    (call $box
      (i64.shr_s (i64.const -1))
      (i64.shr_s (local.get $x) (i64.const 8))))

  (func $pair (type $t2) (param $a i64) (param $b i64) (result i64)
    (call $mput (call $mnew) (local.get $a) (local.get $b)))

  (func $decimals (type $t0) (result i64)
    (i64.const 4))

  ;; name and symbol: the admin's address as text.
  (func $name (type $t0) (result i64)
    (call $str (call $read (i64.const 0))))

  ;; Writes K and {K: false}. Then takes the amount from {K: over?}, which fails if it is negative, or not zero and the approval
  ;; already over, and puts it back. From then on the local $sp holds K.
  ;; put, bump and auth return Void, which is 2: ctz makes the storage type 1 of it, and eqz the key `false`.
  ;; bump only takes a u32, which checks $exp, and keeps code and instance for the longest time there is.
  (func $approve (type $t4) (param $from i64) (param $sp i64) (param $n i64) (param $exp i64) (result i64)
    (drop (call $str (local.get $sp)))
    (call $delta
      (call $delta
        (call $put
          (call $pair
            (local.tee $sp (call $pair (local.get $from) (local.get $sp)))
            (i64.extend_i32_u (i64.eqz
              (call $put (local.get $sp) (local.get $exp) (i64.ctz (call $bump (local.get $exp) (local.get $exp)))))))
          (local.get $n)
          (i64.ctz (call $auth (local.get $from))))
        (call $akey (local.get $sp)) (local.get $n) (i64.const -1))
      (call $akey (local.get $sp)) (local.get $n) (i64.const 0)))

  ;; `str` fails for all but an Address. Without it a transfer to the Map {K: false} would be an approval that nobody gave.
  (func $credit (type $t3) (param $u i64) (param $to i64) (param $n i64) (result i64)
    (call $delta (call $str (local.get $to)) (local.get $to) (local.get $n) (i64.const 0)))

  ;; What is stored, or an i128 zero (11). Also exported as `balance`.
  (func $read (type $t1) (param $k i64) (result i64)
    (i64.const 11)
    (br_if 0 (i64.eqz (call $has (local.get $k) (i64.const 1))))
    (drop)
    (call $get (local.get $k) (i64.const 1)))

  (export "transfer_from" (func $transfer_from))
  (export "transfer"      (func $transfer))
  (export "__constructor" (func $init))
  (export "balance"       (func $read))
  (export "name"          (func $name))
  (export "allowance"     (func $allowance))
  (export "symbol"        (func $name))
  (export "burn_from"     (func $burn_from))
  (export "mint"          (func $mint))
  (export "burn"          (func $burn))
  (export "approve"       (func $approve))
  (export "decimals"      (func $decimals))

  (@custom "contractenvmetav0" "\00\00\00\00\00\00\00\1e\00\00\00\00")
)
