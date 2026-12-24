// Everything that is the same for every contract, and expensive to be sure about. A client includes this one file, writes a function
// for each transaction its contract needs, and hands it to deliver(). See run.c for that, tx.c for the pieces, and pq/pq.c for how.
#ifndef CORE
#define CORE
#include "base.h"
#include "sys.c"         // the operating system
#include "sha2.c"        // SHA-256, SHA-512, HMAC
#include "curve25519.c"  // what the network itself still wants: Ed25519 for the fee, X25519 for the connection
#include "mldsa.c"       // ML-DSA-65
#include "xdr.c"
#include "strkey.c"
#include "walk.c"        // finding our own entry in what others wrote
#include "tx.c"          // transactions and the pieces of contract calls
#include "net.c"
#include "overlay.c"
#include "consensus.c"   // which ledgers are final
#include "client.c"      // numbers, sending, looking
#include "zstd.c"
#include "store.c"       // what came of it, proven
#include "run.c"
#endif
