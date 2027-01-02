// The keep drive writes a big file piece by piece (docs/pieces.md): only the pieces that changed. These make the
// changes every way a program can, and leave a checksum beside the file in the same save, so that after a restart
// `kp check` can tell whether the drive had the file as memory did.
//   kp make MB          a file of MB megabytes, synced
//   kp append           4 KB more at its end, synced; says how long the sync took
//   kp poke POS         a few bytes changed at POS, synced
//   kp spread N         a few bytes changed in each of the first N pieces, then one sync; says what the sync said
//   kp rand SEED STEPS  STEPS changes of every kind at random places around the borders, a sync now and then, one at the end
//   kp check            after a restart: "kp: whole, N bytes" or "kp: DAMAGED"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#define D "/root/kp"
static unsigned char buf[1 << 20];
static unsigned long rs;
static unsigned long rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static unsigned long sum_file(int f, long *size) {
    unsigned long h = 1469598103934665603ul; long n, all = 0; lseek(f, 0, SEEK_SET);
    while ((n = read(f, buf, sizeof buf)) > 0) { for (long i = 0; i < n; i++) h = (h ^ buf[i]) * 1099511628211ul; all += n; }
    *size = all; return h ^ all;
}
// Writes the file's checksum beside it and syncs both in one go. Returns how long the sync took.
static double seal(int f) {
    long size; unsigned long h = sum_file(f, &size); char line[64]; int n = snprintf(line, sizeof line, "%016lx %ld\n", h, size);
    int s = open(D "/sum", O_CREAT | O_WRONLY | O_TRUNC, 0644); if (write(s, line, n) != n) { puts("kp: cannot write the sum"); exit(1); } close(s);
    double t = now(); if (fsync(f)) { printf("kp: sync failed, errno %d\n", errno); exit(1); } return now() - t;
}
static long place(long size) {       // around the borders of 8 KB and of 2 MB pieces, or anywhere
    unsigned long r = rnd(); long near = (long)(r >> 8) % 41 - 20, at;
    if (r % 8 < 3) at = (long)((r >> 16) % 600) * 8192 + near; else if (r % 8 < 7) at = (long)(1 + (r >> 16) % 3) * (2l << 20) + near * 200; else at = (long)((r >> 16) % (size + 1));
    return at < 0 ? 0 : at;
}
int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    const char *cmd = argc > 1 ? argv[1] : ""; mkdir(D, 0755);
    if (!strcmp(cmd, "check")) {
        int f = open(D "/big", O_RDONLY); char line[64] = ""; int s = open(D "/sum", O_RDONLY); if (s >= 0) { if (read(s, line, 63) < 0) line[0] = 0; close(s); }
        if (f < 0 || !line[0]) { puts("kp: nothing there"); return 1; }
        long size; unsigned long h = sum_file(f, &size), want = strtoul(line, 0, 16); long was = atol(line + 17);
        printf(h == want && size == was ? "kp: whole, %ld bytes\n" : "kp: DAMAGED: %ld bytes, the sum says %ld\n", size, was); return h != want;
    }
    int f = open(D "/big", O_CREAT | O_RDWR, 0644); if (f < 0) { puts("kp: cannot open"); return 1; }
    if (!strcmp(cmd, "make") && argc > 2) {
        long mb = atol(argv[2]); if (ftruncate(f, 0)) return 1;
        for (long m = 0; m < mb; m++) { for (long i = 0; i < (long)sizeof buf; i++) buf[i] = (unsigned char)(i * 7 + m * 13 + (i >> 10)); if (write(f, buf, sizeof buf) != sizeof buf) { printf("kp: write failed at %ld MB\n", m); return 1; } }
        printf("kp: made %ld MB, sync took %.0f ms\n", mb, seal(f) * 1000); return 0;
    }
    if (!strcmp(cmd, "append")) { memset(buf, 'a', 4096); lseek(f, 0, SEEK_END); if (write(f, buf, 4096) != 4096) return 1; printf("kp: appended 4 KB, sync took %.0f ms\n", seal(f) * 1000); return 0; }
    if (!strcmp(cmd, "poke") && argc > 2) { if (pwrite(f, "poked here", 10, atol(argv[2])) != 10) return 1; printf("kp: poked, sync took %.0f ms\n", seal(f) * 1000); return 0; }
    if (!strcmp(cmd, "spread") && argc > 2) {     // a few bytes in each of the first N pieces of 2 MB, then one sync: N pieces to write at once
        for (long i = 0; i < atol(argv[2]); i++) if (pwrite(f, "spread", 6, i * (2l << 20) + 77) != 6) return 1;
        long size; unsigned long h = sum_file(f, &size); char line[64]; int n = snprintf(line, sizeof line, "%016lx %ld\n", h, size);
        int s = open(D "/sum", O_CREAT | O_WRONLY | O_TRUNC, 0644); if (write(s, line, n) != n) return 1; close(s);
        int e = fsync(f) ? errno : 0; printf("kp: spread over %s pieces, sync says %d\n", argv[2], e); return 0;
    }
    if (!strcmp(cmd, "rand") && argc > 3) {
        rs = 88172645463325252ul ^ (strtoul(argv[2], 0, 10) * 2654435761ul); long steps = atol(argv[3]); struct stat st;
        unsigned char *held = 0; long held_at = 0, held_len = 0;      // a shared mapping that stays over several saves
        for (long s = 0; s < steps; s++) {
            unsigned long r = rnd(); int what = r % 20; fstat(f, &st); long size = st.st_size, at = place(size), len = 1 + (long)(rnd() % (rnd() % 3 ? 500 : 300000));
            if (at + len > (7l << 20)) { at = at % (6l << 20); if (at + len > (7l << 20)) len = (7l << 20) - at; }
            if (what < 6) { for (long i = 0; i < len; i++) buf[i] = (unsigned char)(r >> 20) + i; if (pwrite(f, buf, len, at) != len) { puts("kp: write failed"); return 1; } }
            else if (what < 8) { if (ftruncate(f, at)) return 1; }                               // cut, or longer with nothing
            else if (what < 9) { if (ftruncate(f, at / 2) || ftruncate(f, size)) return 1; }     // cut short and made as long as before
            else if (what < 12 && size >= 8192) {                                                // through a shared mapping, gone again at once
                long from = (at % size) & ~4095l, n = ((len + 4095) & ~4095l); if (from + n > (size & ~4095l)) n = (size & ~4095l) - from; if (n <= 0) continue;
                unsigned char *m = mmap(0, n, PROT_READ | PROT_WRITE, MAP_SHARED, f, from); if (m == MAP_FAILED) continue;
                for (long i = 0; i < n; i += 1 + r % 1500) m[i] += 1 + (unsigned char)(r >> 30);
                munmap(m, n);
            } else if (what < 14 && size >= 8192) {                                              // a child writes through a mapping of its own and goes
                long from = (at % size) & ~4095l, n = 4096; if (from + n > (size & ~4095l)) continue;
                fflush(stdout); pid_t k = fork();
                if (k == 0) { unsigned char *m = mmap(0, n, PROT_READ | PROT_WRITE, MAP_SHARED, f, from); if (m != MAP_FAILED) m[r % n] ^= 0x5A; _exit(0); }
                int how; waitpid(k, &how, 0);
            } else if (what < 16) {                                                              // a mapping that stays: written now and after later saves
                if (held) { for (long i = 0; i < held_len; i += 1 + r % 3000) held[i] ^= (unsigned char)(r >> 12); if (r & 256) { munmap(held, held_len); held = 0; } }
                else if (size >= 65536) { held_at = (at % size) & ~4095l; held_len = 32768; if (held_at + held_len > (size & ~4095l)) continue;
                    held = mmap(0, held_len, PROT_READ | PROT_WRITE, MAP_SHARED, f, held_at); if (held == MAP_FAILED) held = 0; }
            } else if (what < 17 && size >= 65536) {                                             // written through a mapping that is then made read-only and stays over a save
                long from = (at % size) & ~4095l; if (from + 8192 > (size & ~4095l)) continue;
                unsigned char *m = mmap(0, 8192, PROT_READ | PROT_WRITE, MAP_SHARED, f, from); if (m == MAP_FAILED) continue;
                m[r % 8192] ^= 0x77; mprotect(m, 8192, PROT_READ); if (pwrite(f, "x", 1, 3) != 1) return 1; seal(f); munmap(m, 8192);
            } else if (what < 19) {                                                              // a save in between; the held mapping is written after it, with no call at all
                seal(f); if (held) { fstat(f, &st); if (held_at + held_len <= st.st_size) held[r % held_len] ^= 0x33; }
            } else { lseek(f, 0, SEEK_END); if (write(f, "more", 4) != 4) return 1; }
            // Nothing may be mapped past the end of the file when it is touched again.
            fstat(f, &st); if (held && held_at + held_len > st.st_size) { munmap(held, held_len); held = 0; }
        }
        if (held) munmap(held, held_len);
        seal(f); fstat(f, &st); printf("kp: rand %s done, %ld bytes\n", argv[2], (long)st.st_size); return 0;
    }
    puts("usage: kp make MB | append | poke POS | rand SEED STEPS | check"); return 2;
}
