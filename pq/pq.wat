;; A wallet that a quantum computer is not known to open, and the maker of all wallets like it. 199 bytes, and it stores nothing.
;; It asks for one signature, ML-DSA-65 (FIPS 204), and then agrees to whatever that is for. pq.c is its client.
;;
;; An account creates the first one, with the hash of this code as its salt. That one has no key and is the maker of the others.
;; In the others the salt is the hash of the key. So an address stands for the code and the key, and money can arrive before the wallet exists.
(module
  (type $3 (func (param i64 i64 i64) (result i64)))
  (type $4 (func (param i64 i64 i64 i64) (result i64)))
  (type $1 (func (param i64) (result i64)))
  (type $2 (func (param i64 i64) (result i64)))
  (type $0 (func (result i64)))
  (import "l" "3" (func $create (type $3)))  ;; creator, hash of the code, salt. Only the creator itself may
  (import "c" "B" (func $verify (type $4)))  ;; ML-DSA-65: key, message, signature, context. Stops everything if it is wrong
  (import "c" "_" (func $sha256 (type $1)))
  (import "l" "a" (func $id (type $2)))      ;; creator, salt: the address of the contract they made
  (import "x" "7" (func $self (type $0)))
  (import "x" "0" (func $cmp (type $2)))     ;; 0 if they are the same, otherwise 1 or -1
  (import "m" "1" (func $get (type $2)))     ;; map, key

  ;; $given is a map. false: the signature, true: whoever created this wallet, void: the ML-DSA key. Those words are 0, 1 and 2.
  ;;
  ;; There is no `if`. What the comparison says is what the signature is looked up under. If key and creator lead to this address it is
  ;; 0, where the signature is. 1 is where an address is, which is no signature, and -1 is not a value at all, so both stop everything.
  ;;
  ;; The message is its own context, because fetching an empty one costs 6 bytes. So a signer has to set the context.
  ;; Nobody needs $calls, so that is where the key is kept.
  (func (export "__check_auth") (type $3) (param $hash i64) (param $given i64) (param $calls i64) (result i64)
    (call $verify
      (local.tee $calls (call $get (local.get $given) (i64.const 2)))
      (local.get $hash)
      (call $get (local.get $given)
        (call $cmp (call $self) (call $id (call $get (local.get $given) (i64.const 1)) (call $sha256 (local.get $calls)))))
      (local.get $hash)))

  ;; Anybody may call this. The creator has to be the contract that is asked, and its address comes from $code. So it can create only the
  ;; code whose hash is its own salt: for the first one that is this code. For a wallet it would be code whose hash is a key's hash.
  (func (export "") (type $3) (param $by i64) (param $code i64) (param $salt i64) (result i64)
    (call $create (call $id (local.get $by) (local.get $code)) (local.get $code) (local.get $salt)))

  ;; What every contract has to carry: the protocol it needs, 30.
  (@custom "contractenvmetav0" "\00\00\00\00\00\00\00\1e\00\00\00\00"))
