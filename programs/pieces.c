// A file is kept in pieces of 2 MB (docs/pieces.md; 8 KB with the test switch `pieces=8k`). This does to one file
// what programs do, at places around the borders of both sizes, and folds every answer and every byte read into one
// number. Linux gives the same number for the same seed.
//   pieces rand SEED STEPS     prints "pieces: rand SEED STEPS NUMBER"
//   pieces grow MB             appends to a file up to MB megabytes, a bit at a time, and reads it back: "pieces: grew MB whole"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/stat.h>
#define MOST (5l << 20)
static unsigned long rs, h = 1469598103934665603ul;
static unsigned long rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static void fold(unsigned long v) { h = (h ^ v) * 1099511628211ul; }
static void fold_bytes(const unsigned char *b, long n) { for (long i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ul; fold(n); }
// A place near a border: of 8 KB pieces mostly, of 2 MB pieces often, anywhere sometimes.
static long place(void) {
    unsigned long r = rnd(); long near = (long)(r >> 8) % 41 - 20, at;
    if (r % 8 < 4) at = (long)((r >> 16) % 40) * 8192 + near;
    else if (r % 8 < 7) at = (long)(1 + (r >> 16) % 2) * (2l << 20) + near * 300;
    else at = (long)((r >> 16) % MOST);
    return at < 0 ? 0 : at >= MOST ? MOST - 1 : at;
}
int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    char name[64]; snprintf(name, sizeof name, "/tmp/pieces.%d", (int)getpid());
    static unsigned char buf[70000];
    if (argc > 2 && !strcmp(argv[1], "grow")) {
        long most = atol(argv[2]) << 20, at = 0; int f = open(name, O_CREAT | O_RDWR | O_TRUNC, 0644); unsigned long x = 7;
        while (at < most) {       // odd lengths, so that the end wanders over every kind of border
            long n = 1 + (x = x * 6364136223846793005ul + 1442695040888963407ul) % 60000; if (at + n > most) n = most - at;
            for (long i = 0; i < n; i++) buf[i] = (unsigned char)((at + i) * 31 + ((at + i) >> 11));
            if (write(f, buf, n) != n) { printf("pieces: write failed at %ld (errno %d)\n", at, errno); unlink(name); return 1; }
            at += n;
        }
        long bad = -1; lseek(f, 0, SEEK_SET);
        for (long p = 0; p < most && bad < 0; p += sizeof buf) {
            long n = read(f, buf, sizeof buf);
            for (long i = 0; i < n; i++) if (buf[i] != (unsigned char)((p + i) * 31 + ((p + i) >> 11))) { bad = p + i; break; }
            if (n <= 0) bad = p;
        }
        struct stat st; fstat(f, &st); close(f); unlink(name);
        if (bad >= 0 || st.st_size != most) { printf("pieces: WRONG at byte %ld of %ld\n", bad, (long)st.st_size); return 1; }
        printf("pieces: grew %s MB whole\n", argv[2]); return 0;
    }
    if (argc < 4 || strcmp(argv[1], "rand")) { puts("usage: pieces rand SEED STEPS | pieces grow MB"); return 2; }
    rs = 88172645463325252ul ^ (strtoul(argv[2], 0, 10) * 2654435761ul); long steps = atol(argv[3]);
    int f = open(name, O_CREAT | O_RDWR | O_TRUNC, 0644);
    for (long s = 0; s < steps; s++) {
        unsigned long r = rnd(); int what = r % 16; long at = place(), len = 1 + (long)(rnd() % (rnd() % 4 ? 300 : 66000)); struct stat st;
        if (at + len > MOST) len = MOST - at;
        if (what < 5) {                 // write
            for (long i = 0; i < len; i++) buf[i] = (unsigned char)(r >> 24) + i * 7;
            fold(pwrite(f, buf, len, at));
        } else if (what < 9) {          // read
            long n = pread(f, buf, len, at); fold(n); if (n > 0) fold_bytes(buf, n);
        } else if (what < 11) {         // cut, or lengthen with nothing
            fold(ftruncate(f, at));
        } else if (what < 13) {         // a shared mapping: what is written through it is in the file
            fstat(f, &st); long from = at & ~4095l, size = (len + 4095 + (at & 4095)) & ~4095l;
            if (from + size > st.st_size) { fold(1); continue; }       // past the end there is nothing to map safely
            unsigned char *m = mmap(0, size, PROT_READ | PROT_WRITE, MAP_SHARED, f, from);
            if (m == MAP_FAILED) { fold(2); continue; }
            fold_bytes(m, size); for (long i = 0; i < size; i += 1 + r % 977) m[i] ^= (unsigned char)(r >> 40);
            munmap(m, size); long n = pread(f, buf, size > (long)sizeof buf ? (long)sizeof buf : size, from); fold(n); if (n > 0) fold_bytes(buf, n);
        } else if (what < 15) {         // a private mapping: it reads the file, and what is written to it stays out of the file
            fstat(f, &st); long from = at & ~4095l, size = (len + 4095 + (at & 4095)) & ~4095l;
            if (from + size > st.st_size) { fold(3); continue; }
            unsigned char *m = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE, f, from);
            if (m == MAP_FAILED) { fold(4); continue; }
            fold_bytes(m, size); memset(m, 0xEE, size);
            munmap(m, size); long n = pread(f, buf, size > (long)sizeof buf ? (long)sizeof buf : size, from); fold(n); if (n > 0) fold_bytes(buf, n);
        } else {                        // its size, and an append
            fstat(f, &st); fold(st.st_size); lseek(f, 0, SEEK_END); fold(write(f, "end", 3));
            if (st.st_size + 3 > MOST) fold(ftruncate(f, MOST / 2));
        }
    }
    struct stat st; fstat(f, &st); fold(st.st_size);
    for (long p = 0; p < st.st_size; p += sizeof buf) { long n = pread(f, buf, sizeof buf, p); if (n > 0) fold_bytes(buf, n); }
    close(f); unlink(name);
    printf("pieces: rand %s %ld %016lx\n", argv[2], steps, h); return 0;
}
