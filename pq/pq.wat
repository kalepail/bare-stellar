;; A wallet that a quantum computer is not known to open, and whose keys can be replaced. 209 bytes. pq.c is its client.
;; It asks for one signature, ML-DSA-65 (FIPS 204), by any one of its keys, and then agrees to whatever that is for.
;;
;; On the ledger is only a map: under the SHA-256 of each key that counts, empty bytes. The key itself comes along with each signature.
;; maker.wat creates it, at an address that stands for this code and the first map. So money can arrive before the wallet exists.
(module
  (type $3 (func (param i64 i64 i64) (result i64)))
  (type $4 (func (param i64 i64 i64 i64) (result i64)))
  (type $2 (func (param i64 i64) (result i64)))
  (type $1 (func (param i64) (result i64)))
  (type $0 (func (result i64)))
  (import "c" "B" (func $verify (type $4)))  ;; ML-DSA-65: key, message, signature, context. Stops everything if it is wrong
  (import "l" "_" (func $save (type $3)))    ;; name, value, where
  (import "l" "1" (func $load (type $2)))    ;; name, where
  (import "m" "1" (func $get (type $2)))     ;; map, name. Stops everything if there is nothing under that name
  (import "c" "_" (func $sha256 (type $1)))
  (import "a" "0" (func $ask (type $1)))     ;; does this address agree to this call? Stops everything if not, and otherwise says void
  (import "x" "7" (func $self (type $0)))

  ;; Void is 2, and as a place 2 means the contract's own entry. So 2 is the map's name and its place, and also what $ask answers.
  ;; The constructor is the host's own function. It is given void, the first map, void. Nobody can call it afterwards.
  (export "__constructor" (func $save))

  ;; Other keys from now on, if the wallet agrees to this very call. Paying changes nothing about the keys. An earlier version named the
  ;; next keys in every signature and was 13 bytes smaller, but a payment that somebody had held back brought back a key that was gone.
  ;; What it is given is not checked. A map without a key that somebody has locks the wallet for ever, so the client has to see to that.
  (func (export "") (type $1) (param $keys i64) (result i64)
    (call $save (call $ask (call $self)) (local.get $keys) (i64.const 2)))

  ;; $given is a map. false: the signature, void: the key. Those words are 0 and 2.
  ;; There is no `if`: a key that does not count has nothing in the wallet's map, and that stops everything.
  ;; What a key that counts has there is the context of its signature. It is empty, so this is ML-DSA as everybody signs it.
  ;; Nobody needs $calls, so that is where the key is kept.
  (func (export "__check_auth") (type $3) (param $hash i64) (param $given i64) (param $calls i64) (result i64)
    (call $verify
      (local.tee $calls (call $get (local.get $given) (i64.const 2)))
      (local.get $hash)
      (call $get (local.get $given) (i64.const 0))
      (call $get (call $load (i64.const 2) (i64.const 2)) (call $sha256 (local.get $calls)))))

  ;; What every contract has to carry: the protocol it needs, 30.
  (@custom "contractenvmetav0" "\00\00\00\00\00\00\00\1e\00\00\00\00"))
