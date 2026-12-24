;; Keeps its key whole, 1,952 bytes, and the key can be replaced. 181 bytes, and the cheapest payments. Not for use, see README.md.
(module
  (type $3 (func (param i64 i64 i64) (result i64)))
  (type $4 (func (param i64 i64 i64 i64) (result i64)))
  (type $2 (func (param i64 i64) (result i64)))
  (type $1 (func (param i64) (result i64)))
  (type $0 (func (result i64)))
  (import "c" "B" (func $verify (type $4)))  ;; ML-DSA-65: key, message, signature, context. Stops everything if it is wrong
  (import "l" "_" (func $save (type $3)))    ;; name, value, where
  (import "l" "1" (func $load (type $2)))    ;; name, where
  (import "x" "7" (func $self (type $0)))
  (import "a" "0" (func $ask (type $1)))     ;; does this address agree to this call? Stops everything if not, and otherwise says void

  ;; Void is 2, and as a place 2 means the contract's own entry. The constructor is the host's own function, given void, the key, void.
  (export "__constructor" (func $save))

  ;; Another key from now on, if the wallet agrees to this very call. What it is given is not checked, and a wrong one locks the wallet.
  (func (export "") (type $1) (param $key i64) (result i64)
    (call $save (call $ask (call $self)) (local.get $key) (i64.const 2)))

  ;; The message is its own context, because fetching an empty one costs 6 bytes.
  (func (export "__check_auth") (type $3) (param $hash i64) (param $signature i64) (param $calls i64) (result i64)
    (call $verify (call $load (i64.const 2) (i64.const 2)) (local.get $hash) (local.get $signature) (local.get $hash)))

  ;; What every contract has to carry: the protocol it needs, 30.
  (@custom "contractenvmetav0" "\00\00\00\00\00\00\00\1e\00\00\00\00"))
