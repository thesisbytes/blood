// Files that must survive a restart, for the keep drive.
//   keeps write N   writes version N of every file (temporary file, fsync, rename), then syncs
//   keeps loop      writes version after version for ever, saying "synced N" after each one is on the drive
//   keeps check     every file must be whole and of one version; says which versions it found
//   keeps fill MB   writes one file of that many megabytes and reports what fsync says
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>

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

int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    const char *mode = argc > 1 ? argv[1] : "";
    if (!strcmp(mode, "write") && argc > 2) {
        if (write_all(atoi(argv[2]))) return 1;
        printf("keeps: wrote %d\n", atoi(argv[2])); return 0;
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
    puts("usage: keeps write N | loop | check | fill MB"); return 2;
}
