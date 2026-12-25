// For the tests: a file with this secret key, next to the test program. What signs reads it again each time.
static const char *key_file(const char *program, const u8 seed[32]) {
    static char path[8][600]; static int next;
    char *p = path[next++ % 8], s[57]; usize n = str_len(program); u8 name[12];
    if (n > 500) die("the path of this program is too long");
    if (!sys_random(name, sizeof name)) die("no randomness");     // several can run at once
    copy(p, program, n);
    for (int i = 0; i < 24; i++) p[n++] = "0123456789abcdef"[name[i / 2] >> (i & 1 ? 0 : 4) & 15];
    p[n] = 0;
    strkey_encode(s, STRKEY_SEED, seed); s[56] = '\n';
    const int fd = sys_create_private(p);
    if (fd < 0) die("could not write a key file");
    put_all(fd, s, 57); sys_close(fd);
    wipe(s, sizeof s);
    return p;
}
