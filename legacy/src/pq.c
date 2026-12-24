// Two wallets that a quantum computer cannot empty. Their source is lang/wire/pq.wire and hash.wire. See spec/14.
//
//   pq     wants an ML-DSA-65 signature. The smallest, and its first instance is the maker of the others
//   hash   wants an SLH-DSA one, which is made of nothing but SHA-256, like every address and ledger on Stellar
//
// Neither stores anything. The key's hash, or the key itself, is the salt that the wallet's address was made from, so whoever
// signs brings the key along and the contract checks that it leads to its own address.
//
// An address also stands for whoever created what is there, but not for its code. If an account did, somebody who breaks the
// account's key could be faster and put other code there. So a contract does, one for each kind, that can create nothing else:
// lang/wire/maker.wire. Anybody can use it for anybody. Once the maker is there, money can go to a wallet before it exists.
//
// Both keys come from the same 32 secret bytes as the account's, so there is still only one thing to keep. Breaking Ed25519
// reveals a number that was made from those bytes with SHA-512, and there is no way back from it to them.

// The code is fixed here on purpose: a wallet's address follows from its code's hash, so a better compiler must not change it.
static const u8 PQ[207] = {
    0, 97, 115, 109, 1, 0, 0, 0, 1, 31, 5, 96, 3, 126, 126, 126, 1, 126, 96, 4, 126, 126, 126, 126, 1, 126, 96, 1, 126, 1, 126,
    96, 2, 126, 126, 1, 126, 96, 0, 1, 126, 2, 49, 8, 1, 108, 1, 51, 0, 0, 1, 99, 1, 66, 0, 1, 1, 99, 1, 95, 0, 2, 1, 108, 1,
    97, 0, 3, 1, 120, 1, 55, 0, 4, 1, 120, 1, 48, 0, 3, 1, 109, 1, 49, 0, 3, 1, 98, 1, 52, 0, 4, 3, 3, 2, 0, 0, 7, 19, 2, 12,
    95, 95, 99, 104, 101, 99, 107, 95, 97, 117, 116, 104, 0, 8, 0, 0, 9, 10, 55, 2, 38, 0, 32, 1, 16, 4, 32, 1, 66, 1, 16, 6,
    32, 1, 66, 0, 16, 6, 16, 2, 16, 3, 16, 5, 16, 6, 32, 0, 32, 1, 66, 2, 16, 6, 16, 7, 16, 1, 11, 14, 0, 32, 0, 32, 1, 16, 3,
    32, 1, 32, 2, 16, 0, 11, 0, 30, 17, 99, 111, 110, 116, 114, 97, 99, 116, 101, 110, 118, 109, 101, 116, 97, 118, 48, 0, 0, 0,
    0, 0, 0, 0, 30, 0, 0, 0, 0,
};
static const u8 HASH[1025] = {
    0, 97, 115, 109, 1, 0, 0, 0, 1, 31, 5, 96, 4, 126, 126, 126, 126, 1, 126, 96, 1, 126, 1, 126, 96, 2, 126, 126, 1, 126, 96,
    0, 1, 126, 96, 3, 126, 126, 126, 1, 126, 2, 67, 11, 1, 105, 1, 57, 0, 0, 1, 105, 1, 98, 0, 1, 1, 99, 1, 95, 0, 1, 1, 98, 1,
    49, 0, 0, 1, 98, 1, 51, 0, 2, 1, 98, 1, 56, 0, 1, 1, 120, 1, 48, 0, 2, 1, 120, 1, 55, 0, 3, 1, 108, 1, 97, 0, 2, 1, 118, 1,
    56, 0, 1, 1, 118, 1, 57, 0, 1, 3, 12, 11, 2, 2, 2, 1, 1, 1, 0, 4, 0, 4, 4, 5, 3, 1, 0, 1, 6, 6, 1, 126, 1, 66, 0, 11, 7, 25,
    2, 6, 109, 101, 109, 111, 114, 121, 2, 0, 12, 95, 95, 99, 104, 101, 99, 107, 95, 97, 117, 116, 104, 0, 21, 10, 186, 6, 11,
    20, 0, 32, 0, 66, 32, 134, 66, 4, 132, 32, 1, 66, 32, 134, 66, 4, 132, 16, 4, 11, 23, 0, 32, 0, 66, 4, 32, 1, 66, 32, 134,
    66, 4, 132, 66, 132, 128, 128, 128, 128, 4, 16, 3, 11, 20, 0, 66, 4, 32, 0, 66, 32, 134, 66, 4, 132, 16, 4, 16, 2, 32, 1,
    16, 12, 11, 14, 0, 66, 214, 0, 32, 0, 66, 1, 131, 66, 4, 134, 124, 11, 11, 0, 66, 134, 1, 32, 0, 66, 4, 134, 124, 11, 24, 0,
    32, 0, 167, 35, 0, 167, 65, 16, 252, 10, 0, 0, 35, 0, 66, 16, 124, 36, 0, 66, 0, 1, 11, 95, 0, 3, 64, 32, 1, 167, 4, 64, 32,
    0, 66, 1, 124, 16, 14, 16, 16, 26, 32, 0, 66, 1, 136, 33, 0, 11, 65, 0, 32, 1, 60, 0, 81, 65, 0, 32, 0, 66, 8, 136, 60, 0,
    84, 66, 246, 0, 66, 230, 0, 32, 1, 167, 27, 65, 0, 32, 0, 60, 0, 85, 32, 1, 32, 2, 81, 4, 126, 32, 3, 5, 32, 0, 16, 14, 11,
    16, 13, 26, 32, 1, 66, 1, 124, 34, 1, 32, 2, 88, 13, 0, 11, 66, 0, 1, 11, 56, 0, 3, 64, 32, 2, 66, 1, 134, 32, 0, 66, 3,
    136, 167, 49, 0, 198, 5, 32, 0, 66, 7, 133, 66, 7, 131, 136, 66, 1, 131, 132, 33, 2, 32, 0, 66, 1, 124, 33, 0, 1, 32, 1, 66,
    1, 125, 34, 1, 167, 13, 0, 11, 32, 2, 1, 11, 225, 1, 0, 3, 64, 66, 214, 0, 16, 16, 26, 32, 1, 66, 14, 81, 4, 64, 32, 0, 66,
    12, 126, 66, 12, 32, 0, 16, 18, 66, 0, 66, 12, 32, 0, 16, 15, 16, 17, 26, 5, 65, 0, 32, 0, 60, 0, 81, 32, 0, 66, 32, 81, 4,
    64, 65, 0, 32, 3, 66, 4, 136, 60, 0, 214, 5, 65, 0, 32, 3, 66, 4, 134, 60, 0, 215, 5, 11, 32, 3, 32, 0, 66, 1, 136, 167, 49,
    0, 198, 5, 32, 0, 66, 1, 131, 80, 173, 66, 2, 134, 136, 66, 15, 131, 34, 2, 125, 33, 3, 32, 2, 66, 15, 84, 4, 64, 3, 64, 66,
    4, 65, 0, 32, 2, 60, 0, 85, 66, 132, 128, 128, 128, 224, 12, 16, 4, 16, 2, 66, 4, 66, 132, 128, 128, 128, 224, 10, 66, 132,
    128, 128, 128, 128, 2, 16, 3, 26, 32, 2, 66, 1, 124, 34, 2, 66, 15, 82, 13, 0, 11, 11, 32, 0, 16, 15, 167, 65, 214, 0, 65,
    16, 252, 10, 0, 0, 11, 32, 0, 66, 1, 124, 34, 0, 32, 1, 82, 13, 0, 11, 65, 0, 66, 0, 55, 0, 78, 65, 214, 0, 66, 134, 1, 167,
    32, 1, 66, 4, 134, 167, 252, 10, 0, 0, 66, 0, 1, 11, 170, 1, 0, 3, 64, 66, 0, 32, 2, 32, 0, 32, 1, 66, 24, 134, 16, 0, 16,
    1, 66, 49, 16, 12, 26, 32, 2, 80, 4, 64, 65, 0, 66, 3, 60, 0, 73, 66, 0, 66, 14, 66, 0, 66, 0, 16, 19, 26, 66, 182, 2, 65,
    0, 66, 4, 60, 0, 73, 66, 198, 5, 16, 13, 26, 11, 65, 0, 66, 0, 60, 0, 73, 66, 0, 66, 35, 66, 0, 66, 224, 3, 16, 19, 26, 66,
    134, 5, 65, 0, 66, 1, 60, 0, 73, 32, 1, 16, 14, 16, 13, 26, 65, 0, 66, 2, 55, 0, 73, 32, 1, 66, 1, 66, 9, 66, 198, 5, 16,
    17, 26, 32, 0, 66, 255, 3, 131, 33, 1, 32, 0, 66, 9, 136, 33, 0, 1, 1, 32, 2, 66, 1, 124, 34, 2, 66, 7, 82, 13, 0, 11, 66,
    2, 66, 198, 5, 66, 16, 16, 11, 66, 134, 6, 66, 16, 16, 11, 16, 6, 80, 173, 128, 11, 153, 1, 0, 32, 0, 16, 7, 32, 1, 16, 9,
    32, 1, 16, 10, 34, 2, 32, 2, 16, 5, 34, 1, 66, 132, 128, 128, 128, 128, 218, 7, 125, 80, 173, 128, 66, 4, 66, 132, 128, 128,
    128, 224, 220, 0, 32, 1, 16, 3, 26, 66, 246, 5, 66, 32, 16, 11, 16, 8, 16, 6, 80, 173, 128, 66, 50, 16, 12, 26, 65, 0, 65,
    230, 5, 65, 48, 252, 10, 0, 0, 66, 210, 0, 66, 32, 16, 13, 1, 26, 65, 0, 66, 0, 55, 0, 64, 66, 196, 0, 66, 198, 5, 16, 13,
    1, 26, 66, 150, 6, 36, 0, 65, 0, 65, 246, 5, 65, 16, 252, 10, 0, 0, 65, 16, 65, 0, 65, 33, 252, 11, 0, 66, 170, 1, 66, 54,
    66, 0, 16, 18, 66, 231, 1, 66, 9, 66, 0, 16, 18, 66, 0, 16, 20, 1, 11, 0, 30, 17, 99, 111, 110, 116, 114, 97, 99, 116, 101,
    110, 118, 109, 101, 116, 97, 118, 48, 0, 0, 0, 0, 0, 0, 0, 30, 0, 0, 0, 0,
};
static const u8 MAKER[99] = {
    0, 97, 115, 109, 1, 0, 0, 0, 1, 14, 2, 96, 3, 126, 126, 126, 1, 126, 96, 2, 126, 126, 1, 126, 2, 13, 2, 1, 108, 1, 51, 0, 0,
    1, 108, 1, 97, 0, 1, 3, 2, 1, 0, 7, 4, 1, 0, 0, 2, 10, 16, 1, 14, 0, 32, 0, 32, 1, 16, 1, 32, 1, 32, 2, 16, 0, 11, 0, 30,
    17, 99, 111, 110, 116, 114, 97, 99, 116, 101, 110, 118, 109, 101, 116, 97, 118, 48, 0, 0, 0, 0, 0, 0, 0, 30, 0, 0, 0, 0,
};
static const holder MADE_THE_MAKERS = {false, { // the account that created them, GBU3VYB3TDQXFQZGB5YGIBP4YCHDMZFWVDIY2NSNQO7UVF5DRZPK3VQI. It has no power over them
    105, 186, 224, 59, 152, 225, 114, 195, 38, 15, 112, 100, 5, 252, 192, 142, 54, 100, 182, 168, 209, 141, 54, 77, 131, 191, 74, 151, 163, 142, 94, 173}};

enum { PQ_WALLET = 1, HASH_WALLET };
typedef struct { int kind; u8 seed[32]; mldsa_key m; slh_key s; holder by; } pq_key; // by: who created the wallet, which is its maker
enum { PQ_WORK = 3050000, HASH_WORK = 32800000, HASH_LINKS = 1831 }; // instructions that checking takes, with a little room

static void pq_from_keypair(pq_key *q, int kind, const keypair *k, u8 salt[32]) {
    u8 a[32], b[32];
    q->kind = kind; copy(q->seed, k->seed, 32);
    if (kind == PQ_WALLET) { hmac256(a, k->seed, "bare ML-DSA-65", 14, null, 0); mldsa_from_seed(&q->m, a); sha256(salt, q->m.pub, sizeof q->m.pub); }
    else {
        hmac256(a, k->seed, "bare SLH-DSA-SHA2-128s", 22, null, 0); hmac256(b, k->seed, "bare SLH-DSA-SHA2-128s public", 29, null, 0);
        slh_from_parts(&q->s, a, a + 16, b); copy(salt, q->s.pub, 32);
    }
    wipe(a, sizeof a); wipe(b, sizeof b);
}
// What the wallet is given to look at. Returns how many instructions looking takes, or 0 if something went wrong. The signature is
// checked before anybody sees it, because one from a computer that made a mistake can give the key away.
static u32 w_given(writer *w, const pq_key *q, const u8 payload[32]) {
    static u8 sig[SLH_SIGNATURE];
    u8 msg[34] = {0}, random[32];          // two zeros: an ordinary signature, without a context
    u32 work = 0, links = 0;
    copy(msg + 2, payload, 32);
    if (q->kind == PQ_WALLET) {            // a map, whose keys are false, true and void
        if (!sys_random(random, 32)) return 0;
        mldsa_sign(sig, &q->m, msg, 34, random);
        if (mldsa_verify(sig, q->m.pub, msg, 34)) work = PQ_WORK;
        w_u32(w, SCV_MAP); w_u32(w, 1); w_u32(w, 3);
        w_u32(w, SCV_BOOL); w_u32(w, 0); w_u32(w, SCV_BYTES); w_var(w, q->m.pub, sizeof q->m.pub);
        w_u32(w, SCV_BOOL); w_u32(w, 1); w_holder(w, &q->by);
        w_u32(w, SCV_VOID); w_u32(w, SCV_BYTES); w_var(w, sig, MLDSA_SIGNATURE);
    } else {
        // One of these is up to a quarter more work to check than another. The price is for what a transaction says beforehand, and a
        // repeated one has to say the same. So sign until it is one of the third that take the least, which is about a second.
        for (int tries = 0; tries < 300 && !work; tries++) {
            if (!sys_random(random, 16)) return 0;
            slh_sign(sig, &q->s, msg, 34, random);
            links = slh_verify(sig, q->s.pub, msg, 34);
            if (!links) return 0;
            if (links <= HASH_LINKS) work = HASH_WORK;
        }
        w_u32(w, SCV_VEC); w_u32(w, 1); w_u32(w, 2);
        w_holder(w, &q->by); w_u32(w, SCV_BYTES); w_u32(w, 32 + SLH_SIGNATURE); w_raw(w, sig, 16); w_raw(w, q->s.pub, 32); w_raw(w, sig + 16, SLH_SIGNATURE - 16);
    }
    wipe(random, sizeof random);
    return w->bad ? 0 : work;
}
