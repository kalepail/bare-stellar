;; Creates any contract for anybody, at an address that stands for its code and for everything its constructor gets. 123 bytes.
;; It is on the network once, for all wallets. It keeps nothing, agrees to nothing, and nobody has any power over it.
;;
;; The salt is the SHA-256 of the arguments and the code's hash. So whoever knows both knows the address beforehand and can send money
;; there, and nobody can put anything else in that place: other code or other arguments lead to another address.
(module
  (type $4 (func (param i64 i64 i64 i64) (result i64)))
  (type $2 (func (param i64 i64) (result i64)))
  (type $1 (func (param i64) (result i64)))
  (import "l" "e" (func $create (type $4)))  ;; creator, hash of the code, salt, what the constructor gets. Only the creator itself may
  (import "b" "_" (func $bytes (type $1)))   ;; any value as bytes, in one way only
  (import "b" "e" (func $append (type $2)))  ;; bytes, bytes
  (import "c" "_" (func $sha256 (type $1)))

  ;; $self is this contract's own address. Fetching it would cost more, and with any other the creation fails, or that one has to agree and
  ;; it is another address. Nobody looks at $unused, which saves a type of its own.
  (func (export "") (type $4) (param $self i64) (param $code i64) (param $args i64) (param $unused i64) (result i64)
    (call $create (local.get $self) (local.get $code)
      (call $sha256 (call $append (call $bytes (local.get $args)) (local.get $code)))
      (local.get $args)))

  ;; What every contract has to carry: the protocol it needs, 30.
  (@custom "contractenvmetav0" "\00\00\00\00\00\00\00\1e\00\00\00\00"))
