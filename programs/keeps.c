// Files that must survive a restart, for the keep drive.
//   keeps write N   writes version N of every file (temporary file, fsync, rename), then syncs
//   keeps loop      writes version after version for ever, saying "synced N" after each one is on the drive
//   keeps check     every file must be whole and of one version; says which versions it found
//   keeps fill MB   writes one file of that many megabytes and reports what fsync says
//   keeps holes     fills the drive with small files until it is full, removes every other one, and goes on: every
//                   save must work while there is room. "keeps holes check" counts them and reads each
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sys/wait.h>
#include <sys/mman.h>

#define FILES 12
static char dir[] = "/root/kept";
// The last one is bigger than the pieces the kernel writes and checks (256 KB).
static long size_of(int i) { return i == FILES - 1 ? 300000 : 100 + i * 7919 % 150000; }

// Byte j of file i in version v: the version is in every byte, so a mix of two versions shows.
static unsigned char byte_of(int i, long j, int v) { return (unsigned char)(v * 31 + i * 7 + j % 251); }

static int put(int i, int v) {
    char tmp[64], name[64]; long n = size_of(i); unsigned char *b = malloc(n + 8);
    snprintf(tmp, sizeof tmp, "%s/f%d.tmp", dir, i); snprintf(name, sizeof name, "%s/f%d", dir, i);
    memcpy(b, &v, 4); for (long j = 4; j < n; j++) b[j] = byte_of(i, j, v);
    int f = open(tmp, O_CREAT | O_WRONLY | O_TRUNC, i == 0 ? 0600 : 0644); if (f < 0) return -1;
    long w = write(f, b, n); int s = fsync(f); close(f); free(b);
    if (w != n || s != 0) return -1;
    return rename(tmp, name);
}

static int write_all(int v) {
    mkdir(dir, 0755);
    for (int i = 0; i < FILES; i++) if (put(i, v) != 0) { printf("keeps: could not write file %d of version %d (errno %d)\n", i, v, errno); return 1; }
    int d = open(dir, O_RDONLY); int s = fsync(d); close(d);
    if (s != 0) { printf("keeps: sync failed (errno %d)\n", errno); return 1; }
    return 0;
}

// Small files fill the drive, and every other one goes: the free blocks lie one by one. Then empty files with very long
// names make the table grow, which has to go into those.
#define MANY 20000
static char here[MANY], deep[700];
static void hole_folders(void) {
    strcpy(deep, "/root/holes"); mkdir(deep, 0755);
    for (int i = 0; i < 2; i++) { int n = strlen(deep); deep[n] = '/'; memset(deep + n + 1, 'd', 200); deep[n + 201] = 0; mkdir(deep, 0755); }
}
static void hole_name(char *out, int k) { sprintf(out, "/root/holes/%06d", k); }
static int hole_make(int k) { char n[1024]; hole_name(n, k); int f = open(n, O_CREAT | O_WRONLY | O_TRUNC, 0644); if (f < 0) return -1; dprintf(f, "%d", k); close(f); here[k] = 1; return 0; }
static void hole_drop(int k) { char n[1024]; hole_name(n, k); unlink(n); here[k] = 0; }
static int hole_sync(void) { int d = open("/root/holes", O_RDONLY), s = fsync(d); close(d); return s; }
static int holes(void) {
    int k = 0, count = 0, full = 0; hole_folders();
    while (k < MANY - 100 && !full) { for (int i = 0; i < 100; i++, count++) if (hole_make(k++)) { puts("keeps: holes: memory is full"); return 1; } full = hole_sync() != 0; }
    if (!full) { puts("keeps: holes: the drive is too big for this"); return 1; }
    for (int j = k; full && j > 0;) { for (int i = 0; i < 25 && j > 0; i++, count--) hole_drop(--j); full = hole_sync() != 0; }
    int most = count;
    for (int round = 0; round < 6; round++) {
        for (int i = 0, odd = 0; i < k; i++) if (here[i] && (odd ^= 1)) { hole_drop(i); count--; }
        if (hole_sync()) { printf("keeps: holes: NOT SAVED at %d of %d files (errno %d)\n", count, most, errno); return 1; }
        while (count < most * 6 / 10 && k < MANY) { hole_make(k++); count++; }
        if (hole_sync()) { printf("keeps: holes: NOT SAVED at %d of %d files again (errno %d)\n", count, most, errno); return 1; }
    }
    while (k < MANY && hole_sync() == 0) for (int i = 0; i < 25; i++) { hole_make(k++); count++; }
    for (int i = 0, odd = 0; i < k; i++) if (here[i] && (odd ^= 1)) { hole_drop(i); count--; }
    if (hole_sync()) { printf("keeps: holes: NOT SAVED after removing from a full drive (errno %d)\n", errno); return 1; }
    for (int i = 0; i < 600; i++) { char n[1024]; int at = sprintf(n, "%s/%04d", deep, i); memset(n + at, 'n', 200); n[at + 200] = 0; int f = open(n, O_CREAT | O_WRONLY, 0644); if (f < 0) { puts("keeps: holes: no long name"); return 1; } close(f); }
    if (hole_sync()) { printf("keeps: holes: NOT SAVED with long names, %d files (errno %d)\n", count, errno); return 1; }
    printf("keeps: holes: %d files left of %d\n", count, most); return 0;
}
static int holes_check(void) {
    hole_folders(); int names = 0; DIR *e2 = opendir(deep); while (e2 && readdir(e2)) names++; if (names != 602) { printf("keeps: holes: DAMAGED: %d long names\n", names - 2); return 1; }
    DIR *d = opendir("/root/holes"); int count = 0; if (!d) { puts("keeps: holes: no folder"); return 1; }
    for (struct dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.' || e->d_name[0] == 'd') continue;
        char n[1024], b[32] = {0}; snprintf(n, sizeof n, "/root/holes/%s", e->d_name); int f = open(n, O_RDONLY); read(f, b, 31); close(f);
        if (atoi(b) != atoi(e->d_name) || !b[0]) { printf("keeps: holes: DAMAGED: %.6s says %s\n", e->d_name, b); return 1; }
        count++;
    }
    printf("keeps: holes: %d files left, whole\n", count); return 0;
}

int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    const char *mode = argc > 1 ? argv[1] : "";
    if (!strcmp(mode, "write") && argc > 2) {
        if (write_all(atoi(argv[2]))) return 1;
        printf("keeps: wrote %d\n", atoi(argv[2])); return 0;
    }
    // A file written through a shared mapping: what is put there is in the file, for every process that maps it, also
    // after the file grew and its bytes moved; and it is saved when the mapping goes. `map` writes, `mapped` looks after a restart.
    if (!strcmp(mode, "map") || !strcmp(mode, "mapped")) {
        char name[64]; snprintf(name, sizeof name, "%s/through", dir); mkdir(dir, 0755);
        long small = 3 * 4096, big = 40 * 4096; int good = 1;
        if (!strcmp(mode, "map")) {
            int f = open(name, O_CREAT | O_TRUNC | O_RDWR, 0644); if (f < 0 || ftruncate(f, small)) { puts("keeps: cannot make the file"); return 1; }
            unsigned char *m = mmap(0, small, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
            if (m == MAP_FAILED) { printf("keeps: no shared mapping (errno %d)\n", errno); return 1; }
            for (long i = 0; i < small; i++) m[i] = (unsigned char)(i * 7);
            unsigned char b[16]; good &= pread(f, b, 16, 4096) == 16 && b[3] == (unsigned char)((4096 + 3) * 7);   // read() sees what the mapping wrote
            good &= pwrite(f, "W", 1, 5) == 1 && m[5] == 'W';                                                       // and the mapping what write() wrote
            pid_t k = fork(); if (k == 0) { m[6] = 'C'; _exit(0); } int st; waitpid(k, &st, 0); good &= m[6] == 'C';  // another process, the same bytes
            good &= ftruncate(f, big) == 0 && m[6] == 'C' && m[4095] == (unsigned char)(4095 * 7);                 // the file grew: the old mapping still holds
            m[7] = 'G'; good &= pread(f, b, 1, 7) == 1 && b[0] == 'G';                                               // and still writes to the file
            unsigned char *m2 = mmap(0, big, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0); good &= m2 != MAP_FAILED && m2[7] == 'G';
            for (long i = small; i < big; i++) m2[i] = (unsigned char)(i * 11);
            munmap(m, small); munmap(m2, big); close(f);
            printf("keeps: map %s\n", good ? "written through" : "WRONG"); return !good;
        }
        int f = open(name, O_RDONLY); unsigned char *b = malloc(big); long n = f < 0 ? -1 : read(f, b, big);
        good = n == big && b[5] == 'W' && b[6] == 'C' && b[7] == 'G';
        for (long i = 8; good && i < big; i++) good = b[i] == (unsigned char)(i < small ? i * 7 : i * 11);
        printf("keeps: mapped file %s\n", good ? "whole" : "WRONG"); return !good;
    }
    if (!strcmp(mode, "loop")) {
        for (int v = argc > 2 ? atoi(argv[2]) : 1;; v++) { if (write_all(v)) return 1; printf("keeps: synced %d\n", v); }
    }
    if (!strcmp(mode, "check")) {
        int low = 1 << 30, high = 0, found = 0;
        for (int i = 0; i < FILES; i++) {
            char name[64]; snprintf(name, sizeof name, "%s/f%d", dir, i);
            int f = open(name, O_RDONLY); if (f < 0) continue;
            struct stat st; fstat(f, &st); long n = size_of(i); unsigned char *b = malloc(n + 8); long r = read(f, b, n + 8); close(f);
            int v; memcpy(&v, b, 4);
            if (st.st_size != n || r != n) { printf("keeps: DAMAGED: file %d has %ld bytes, wants %ld\n", i, (long)st.st_size, n); return 1; }
            for (long j = 4; j < n; j++) if (b[j] != byte_of(i, j, v)) { printf("keeps: DAMAGED: file %d mixes versions at byte %ld\n", i, j); return 1; }
            if (i == 0 && (st.st_mode & 0777) != 0600) { printf("keeps: DAMAGED: file 0 has mode %o, wants 600\n", st.st_mode & 0777); return 1; }
            free(b); found++; if (v < low) low = v; if (v > high) high = v;
        }
        if (!found) { puts("keeps: no files"); return 0; }
        // Files are replaced one after another, so a save can catch two neighbouring versions, never more.
        if (found != FILES && low != 1) { printf("keeps: DAMAGED: only %d of %d files\n", found, FILES); return 1; }
        if (high - low > 1) { printf("keeps: DAMAGED: versions %d to %d together\n", low, high); return 1; }
        printf("keeps: whole, %d files, version %d (newest %d)\n", found, low, high); return 0;
    }
    if (!strcmp(mode, "fill") && argc > 2) {
        long n = atol(argv[2]) << 20, done = 0; static char chunk[1 << 16]; memset(chunk, 'k', sizeof chunk);
        mkdir(dir, 0755); int f = open("/root/kept/big", O_CREAT | O_WRONLY | O_TRUNC, 0644);
        while (done < n) { long w = write(f, chunk, sizeof chunk); if (w <= 0) break; done += w; }
        int s = fsync(f), e = errno; close(f);
        printf("keeps: wrote %ld MB, fsync says %d (errno %d)\n", done >> 20, s, s ? e : 0);
        unlink("/root/kept/big"); return 0;
    }
    if (!strcmp(mode, "holes")) return argc > 2 ? holes_check() : holes();
    puts("usage: keeps write N | loop | check | fill MB | holes [check]"); return 2;
}
