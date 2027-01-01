// Hard links on the keep drive (docs/links.md): names made here must be there after a restart, as names of one file.
//   lkeep make     a file with three names in kept folders; one made under /tmp and then named in a kept folder; a
//                  file of the disk image given a second name; a name the disk image has for another file, taken over
//   lkeep check    after a restart: all of that as it was left
//   lkeep step2    removes the name the file was first made under, and writes through another
//   lkeep check2   after a restart: that
//   lkeep whole    whatever is there is consistent: every name that exists leads to the right file with the right
//                  bytes, and each file counts as many names as it has. For power cuts in the middle of all this.
//   lkeep try      one link outside /tmp, and what came of it
//   lkeep full     files with names of 900 letters until no more fit, each tenth with a second name, and a save of them;
//   lkeep full2    after a restart: how many are there
//   lkeep big      a file of 1 MB with two names; lkeep big2 removes the one it was made under, and nothing else
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#define D "/root/lk"
static const char *A[] = { D "/a", D "/b", D "/sub/c", 0 }, *TH = "/bin/threads";   // one file, and a fourth name for it that the image has for another
static const char *T[] = { D "/d", "/tmp/lk/t", 0 };                              // made under /tmp
static const char *H[] = { "/bin/hello", D "/h", 0 };                             // a file of the image
static const char *S[] = { D "/s1", D "/sub/s2", 0 };                             // a symbolic link with two names
static void put(const char *name, const char *text) { int d = open(name, O_CREAT | O_WRONLY | O_TRUNC, 0644); if (d < 0 || write(d, text, strlen(text)) < 0) { printf("lkeep: cannot write %s\n", name); exit(1); } close(d); }
static int has(const char *name, const char *text) { char b[4096]; int d = open(name, O_RDONLY); if (d < 0) return 0; long n = read(d, b, sizeof b - 1); close(d); if (n < 0) return 0; b[n] = 0; return !strcmp(b, text); }
// How many of these names are there; -1 if they are not one file, or the file counts another number of names.
static int group(const char **names, int extra) {
    struct stat first, st; int n = 0;
    for (int i = 0; names[i]; i++) { if (lstat(names[i], &st)) continue; if (!n) first = st; else if (st.st_ino != first.st_ino) return -1; n++; }
    return n && first.st_nlink != n + extra ? -1 : n;
}
static int sync_all(void) { int d = open(D, O_RDONLY); int e = fsync(d); close(d); return e; }
int main(int argc, char **argv) {
    if (argc > 1 && !strncmp(argv[1], "full", 4)) {   // names fill the kernel's memory as far as they may: that must still be saved, and come back on the same machine
        char part[201], name[200]; memset(part, 'y', 200); part[200] = 0; int made = 0, two = 0; struct stat st; mkdir("/root/full", 0755); if (chdir("/root/full")) return 1;
        for (int i = 0; i < 4; i++) { mkdir(part, 0755); if (chdir(part)) return 1; }
        for (;; made++) {
            snprintf(name, sizeof name, "%090d", made);
            if (argv[1][4]) { if (stat(name, &st)) break; two += st.st_nlink == 2; continue; }
            int d = open(name, O_CREAT | O_WRONLY, 0644); if (d < 0) break; close(d);
            if (made % 10 == 0) { snprintf(name, sizeof name, "%090d.2", made); char old[200]; snprintf(old, sizeof old, "%090d", made); two += !link(old, name); }
        }
        if (!argv[1][4]) { int d = open(".", O_RDONLY); int e = fsync(d); printf("lkeep: full at %d files, %d with two names, fsync %d\n", made, two, e); }
        else printf("lkeep: back %d files, %d with two names\n", made, two);
        return 0;
    }
    setvbuf(stdout, 0, _IONBF, 0);
    const char *cmd = argc > 1 ? argv[1] : "";
    if (!strcmp(cmd, "make")) {
        mkdir(D, 0755); mkdir(D "/sub", 0755); mkdir("/tmp/lk", 0755);
        put(A[0], "one file, three names"); put(T[1], "made where nothing is kept");
        int bad = 0;
        bad += link(A[0], A[1]) != 0; bad += link(A[1], A[2]) != 0;
        bad += link(T[1], T[0]) != 0;
        bad += link(H[0], H[1]) != 0;
        bad += unlink(TH) != 0; bad += link(A[2], TH) != 0;
        bad += symlink("a", S[0]) != 0; bad += link(S[0], S[1]) != 0;
        if (bad) { printf("lkeep: %d calls failed, the last with errno %d\n", bad, errno); return 1; }
        if (sync_all()) { printf("lkeep: sync failed, errno %d\n", errno); return 1; }
        puts("lkeep: made"); return 0;
    }
    if (!strcmp(cmd, "step2")) {
        if (unlink(A[0])) { puts("lkeep: unlink failed"); return 1; }
        put(A[1], "written through the second name");
        if (sync_all()) { printf("lkeep: sync failed, errno %d\n", errno); return 1; }
        puts("lkeep: step 2 made"); return 0;
    }
    if (!strcmp(cmd, "big") || !strcmp(cmd, "big2") || !strcmp(cmd, "big3")) {
        struct stat st; static char block[1 << 20]; memset(block, 'b', sizeof block);
        if (cmd[3] == 0) { mkdir(D, 0755); int d = open(D "/big1", O_CREAT | O_WRONLY, 0644); if (write(d, block, sizeof block) != sizeof block || link(D "/big1", D "/big2")) { puts("lkeep: big failed"); return 1; } close(d); }
        if (cmd[3] == '2' && unlink(D "/big1")) { puts("lkeep: big2 failed"); return 1; }
        if (cmd[3] != '3' && sync_all()) { puts("lkeep: sync failed"); return 1; }
        int n = !stat(D "/big2", &st) ? (int)st.st_nlink : 0, gone = stat(D "/big1", &st) != 0;
        printf("lkeep: big has %d names, the first %s, %ld bytes\n", n, gone ? "gone" : "there", n ? (long)st.st_size * 0 + (long)(stat(D "/big2", &st), st.st_size) : 0L); return 0;
    }
    if (!strcmp(cmd, "try")) {
        mkdir(D, 0755); put(D "/one", "x"); int r = link(D "/one", D "/two");
        printf("lkeep: link outside /tmp says %d (errno %d)\n", r, r ? errno : 0);
        printf("lkeep: sync says %d\n", sync_all()); return 0;
    }
    // Whether /bin/threads is the fourth name of the file, or the image's own program again.
    struct stat st, th; int threads = 0;
    for (int i = 0; A[i]; i++) if (!lstat(A[i], &st) && !lstat(TH, &th) && st.st_ino == th.st_ino) threads = 1;
    int a = group(A, threads), t = group(T, 0), h = group(H, 0);
    // The link: both names or neither, one link, and it says what it said.
    char says[64] = ""; int sl = group(S, 0); long sn = sl > 0 ? readlink(S[sl == 2 ? 1 : 0], says, sizeof says - 1) : 0;
    if (sl == 1 || (sl == 2 && (sn != 1 || says[0] != 'a' || !S_ISLNK((lstat(S[1], &st), st.st_mode))))) sl = -1;
    int first = has(A[1], "one file, three names"), second = has(A[1], "written through the second name");
    if (!strcmp(cmd, "check")) {
        int ok = sl == 2 && a == 3 && threads && first && has(TH, "one file, three names") && t == 1 && has(T[0], "made where nothing is kept") && h == 2;
        printf(ok ? "lkeep: all names there, each file one file\n" : "lkeep: WRONG: %d of 3 names and the fourth, %d of the /tmp one, %d of the image's, text %d\n", a, t, h, first); return !ok;
    }
    if (!strcmp(cmd, "check2")) {
        int gone = lstat(A[0], &st) != 0;
        int ok = sl == 2 && a == 2 && threads && gone && second && has(A[2], "written through the second name") && has(TH, "written through the second name") && t == 1 && h == 2;
        printf(ok ? "lkeep: the first name is gone, the others hold the new text\n" : "lkeep: WRONG: %d of 2 names, first gone %d, %d, %d, text %d\n", a, gone, t, h, second); return !ok;
    }
    if (!strcmp(cmd, "whole")) {
        // A name under /tmp is gone after a restart, so the /tmp-made file has one name or none; the image's file has
        // its own name always.
        int ok = sl >= 0 && a >= 0 && t >= 0 && t <= 1 && h >= 1 && (a == 0 || first || second) && (t == 0 || has(T[0], "made where nothing is kept"));
        if (lstat(TH, &th) || (!threads && th.st_nlink != 1)) ok = 0;      // the image's program, or the fourth name: never nothing
        printf(ok ? "lkeep: whole, %d %d %d names%s\n" : "lkeep: BROKEN: %d %d %d%s\n", a, t, h, threads ? " and the fourth" : ""); return !ok;
    }
    puts("usage: lkeep make | check | step2 | check2 | whole | try"); return 2;
}
