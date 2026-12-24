// Unpacked files from the store, for ledgers.py: does each check out against the hash of its own header, and can all events be read?
#include "../src/core.c"
static u8 b[sizeof file];
static u64 events;
static void one_more(reader e, const u8 *hash, const void *what) { (void)e; (void)hash; (void)what; events++; }
ENTRY {
    int bad = 0; u64 results = 0;
    for (int i = 1; i < argc; i++) {
        const i64 n = read_file(argv[i], b, sizeof b);
        reader r = r_over(b, n < 16 ? 0 : (usize)n), h = r, did = r; u8 before[32];
        r_raw(&h, 16); walk(&h, "!");
        const u8 *hash = r_hash(&h);
        const bool ok = !h.bad && check_ledger(r, load32be(b), hash, &did, before) == RESULT_OK && each_event(did, one_more, null);
        if (ok) results += load32be(did.p); else { print("cannot read "); print(argv[i]); print("\n"); bad = 1; }
    }
    print_u64((u64)argc - 1); print(" ledgers with "); print_u64(results); print(" transactions and "); print_u64(events); print(" events\n");
    return bad;
}
