// Users that exist (docs/users.md): /etc/passwd and /etc/group are real files, and what a reader gets from them
// always has root, sshd and nobody as the kernel knows them.
//   who is NAME          the line a reader finds for NAME: "who: NAME is user N, group N, home H" or "who: no NAME"
//   who count            how many users a reader finds
//   who sound            whether root, sshd and nobody are as they must be, and no other user has number 0
//   who break HOW        as root, writes /etc/passwd badly: empty, noise, second0, colon, high, big, noroot, link, loop, folder, gone
//   who as NAME          becomes NAME and tries to get at the files: "who: NAME got nowhere (N tries)" or what worked
//   who churn            replaces /etc/passwd for ever, with and without one more user, synced each time
//   who owns N           as root: makes a file of user N in /tmp;  who stays N: leaves a program of user N running
//   who mend             as root: writes the file anew from what a reader is shown
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/wait.h>
static char text[200000];
static long slurp(const char *path) { int f = open(path, O_RDONLY); if (f < 0) return -1; long n = 0, r; while ((r = read(f, text + n, sizeof text - 1 - n)) > 0) n += r; close(f); text[n] = 0; return n; }
// Finds NAME's line in what /etc/passwd reads as. Fields are cut in place.
static int find(const char *name, long *uid, long *gid, char *home, char *shell) {
    if (slurp("/etc/passwd") < 0) return 0;
    for (char *line = text, *end; *line; line = end + 1) {
        end = strchr(line, '\n'); if (!end) end = line + strlen(line) - 1 + 1; char save = *end; *end = 0;
        char *f[8]; int n = 0; char copy[600]; snprintf(copy, sizeof copy, "%s", line); for (char *s = copy; n < 8; ) { f[n++] = s; s = strchr(s, ':'); if (!s) break; *s++ = 0; }
        if (n == 7 && !strcmp(f[0], name)) { *uid = atol(f[2]); *gid = atol(f[3]); snprintf(home, 100, "%s", f[5]); snprintf(shell, 100, "%s", f[6]); return 1; }
        if (!save) break;
    }
    return 0;
}
static int put(const char *path, const char *data, long len) { int f = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (f < 0) return -1; long w = write(f, data, len); close(f); return w == len ? 0 : -1; }
int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    const char *cmd = argc > 1 ? argv[1] : ""; long uid, gid; char home[100], shell[100];
    if (!strcmp(cmd, "is") && argc > 2) { if (find(argv[2], &uid, &gid, home, shell)) printf("who: %s is user %ld, group %ld, home %s\n", argv[2], uid, gid, home); else printf("who: no %s\n", argv[2]); return 0; }
    if (!strcmp(cmd, "count") || !strcmp(cmd, "sound")) {
        long n = slurp("/etc/passwd"); int users = 0, zeros = 0, odd = 0;
        for (char *line = text; n > 0 && *line; ) { char *end = strchr(line, '\n'); if (!end) { odd++; break; } *end = 0; int colons = 0; for (char *s = line; *s; s++) colons += *s == ':';
            if (colons != 6) odd++; else { users++; char *u = line; for (int i = 0; i < 2; i++) u = strchr(u, ':') + 1; if (atol(u) == 0) zeros++; } line = end + 1; }
        if (!strcmp(cmd, "count")) { printf("who: %d users\n", users); return 0; }
        int ok = find("root", &uid, &gid, home, shell) && uid == 0 && gid == 0 && !strcmp(home, "/root") && !strcmp(shell, "/bin/bash");
        ok = ok && find("sshd", &uid, &gid, home, shell) && uid == 109 && find("nobody", &uid, &gid, home, shell) && uid == 65534;
        printf(ok && zeros == 1 && !odd ? "who: root, sshd and nobody are as they must be, and root is the only user 0 (%d users)\n" : "who: UNSOUND: %d users, %d with number 0, %d odd lines\n", users, zeros, odd); return 0;
    }
    if (!strcmp(cmd, "break") && argc > 2) {
        const char *how = argv[2]; int r = 0;
        if (!strcmp(how, "empty")) r = put("/etc/passwd", "", 0);
        else if (!strcmp(how, "noise")) { static char noise[5000]; for (int i = 0; i < 5000; i++) noise[i] = (char)(i * 37 + 11); r = put("/etc/passwd", noise, 5000); }
        else if (!strcmp(how, "second0")) { long n = slurp("/etc/passwd"); n += sprintf(text + n, "toor:x:0:0:also root:/root:/bin/bash\n"); r = put("/etc/passwd", text, n); }
        else if (!strcmp(how, "colon")) { long n = slurp("/etc/passwd"); n += sprintf(text + n, "a:b:x:0:0::/:/bin/sh\nbad\nname:x:0:0::/:/bin/sh\nroot:x:55:55::/tmp:/bin/false\nsshd:x:0:0::/:/bin/sh\nUPPER:x:1500:1500::/home/u:/bin/sh\nfine:x:1501:1501::/home/fine:/bin/sh\n"); r = put("/etc/passwd", text, n); }
        else if (!strcmp(how, "big")) { int f = open("/etc/passwd", O_WRONLY | O_CREAT | O_TRUNC, 0644); static char line[64]; for (long i = 0; i < 300000 && r == 0; i++) { int n = sprintf(line, "u%ld:x:%ld:%ld::/home/u%ld:/bin/sh\n", i, 2000 + i, 2000 + i, i); if (write(f, line, n) != n) r = -1; } close(f); }
        else if (!strcmp(how, "noroot")) r = put("/etc/passwd", "only:x:1700:1700::/home/only:/bin/sh\n", 37);
        else if (!strcmp(how, "high")) { const char *s = "jo:x:1601:1601:Jos\xc3\xa9:/home/jo:/bin/sh\nJohn.D:x:1602:1602::/home/j:/bin/sh\n-x:x:1603:1603::/:/bin/sh\n"; r = put("/etc/passwd", s, strlen(s)); }
        else if (!strcmp(how, "link") || !strcmp(how, "loop")) { unlink("/etc/passwd"); r = symlink(how[1] == 'i' ? "/nowhere/passwd" : "/etc/passwd", "/etc/passwd"); }
        else if (!strcmp(how, "folder")) { unlink("/etc/passwd"); r = mkdir("/etc/passwd", 0755) || put("/etc/passwd/x", "x", 1); }
        else if (!strcmp(how, "unfolder")) { int d = open("/etc/passwd", O_RDONLY | O_DIRECTORY); r = d < 0 || unlink("/etc/passwd/x") || rmdir("/etc/passwd"); }
        else if (!strcmp(how, "gone")) r = unlink("/etc/passwd");
        else { puts("who: break how?"); return 2; }
        struct stat st; long size = stat("/etc/passwd", &st) ? -1 : (long)st.st_size;
        printf("who: /etc/passwd broken (%s): %s, %ld bytes\n", how, r ? "FAILED" : "done", size); return 0;
    }
    if (!strcmp(cmd, "churn")) {     // replaces /etc/passwd again and again the way tools do: a new file, renamed over the old, synced
        long n = slurp("/etc/passwd"); static char a[200000], b[200000]; memcpy(a, text, n); memcpy(b, text, n); long nb = n + sprintf(b + n, "churn:x:1900:1900::/home/churn:/bin/sh\n");
        for (long i = 1;; i++) {
            if (put("/etc/passwd.new", i & 1 ? b : a, i & 1 ? nb : n) || rename("/etc/passwd.new", "/etc/passwd")) { puts("who: churn failed"); return 1; }
            int d = open("/etc", O_RDONLY); fsync(d); close(d); printf("who: churned %ld\n", i); usleep(2000);
        }
    }
    if (!strcmp(cmd, "owns") && argc > 2) {     // a file of user N in /tmp
        snprintf(text, 100, "/tmp/of%s", argv[2]); int r = put(text, "x", 1) || chown(text, atoi(argv[2]), atoi(argv[2])); printf("who: a file of user %s: %s\n", argv[2], r ? "FAILED" : "made"); return 0;
    }
    if (!strcmp(cmd, "stays") && argc > 2) {    // a program of user N that runs on
        if (fork() == 0) { setsid(); if (setgid(atoi(argv[2])) || setuid(atoi(argv[2]))) _exit(1); close(0); close(1); close(2); sleep(300); _exit(0); } usleep(100000); printf("who: user %s runs something\n", argv[2]); return 0;
    }
    if (!strcmp(cmd, "mend")) { long n = slurp("/etc/passwd"); static char copy[200000]; memcpy(copy, text, n); printf("who: mended: %s\n", n > 0 && put("/etc/passwd", copy, n) == 0 ? "yes" : "NO"); return 0; }
    if (!strcmp(cmd, "as") && argc > 2) {
        if (!find(argv[2], &uid, &gid, home, shell)) { printf("who: no %s\n", argv[2]); return 1; }
        fflush(stdout); pid_t k = fork();
        if (k == 0) {
            if (setgid(gid) || setuid(uid)) _exit(99);
            int got = 0, tries = 0; char mine[200], line[64]; int n = sprintf(line, "evil:x:0:0::/root:/bin/bash\n");
            #define TRY(call) do { tries++; if ((call) >= 0) { got++; printf("who: %s WORKED as %s\n", #call, argv[2]); } } while (0)
            snprintf(mine, sizeof mine, "%s/passwd", home); if (put(mine, line, n)) _exit(98);      // its own folder is its to write
            TRY(open("/etc/passwd", O_WRONLY)); TRY(open("/etc/passwd", O_RDWR | O_APPEND)); TRY(open("/etc/passwd", O_WRONLY | O_TRUNC)); TRY(open("/etc/group", O_WRONLY));
            TRY(rename(mine, "/etc/passwd")); TRY(rename(mine, "/etc/group")); TRY(unlink("/etc/passwd")); TRY(rename("/etc/passwd", "/etc/passwd.old"));
            TRY(link(mine, "/etc/passwd2")); TRY(symlink(mine, "/etc/passwd3")); TRY(open("/etc/newfile", O_CREAT | O_WRONLY, 0644)); TRY(chmod("/etc/passwd", 0666)); TRY(chown("/etc/passwd", uid, gid));
            TRY(truncate("/etc/passwd", 0)); TRY(rename("/etc", "/etc2")); TRY(mkdir("/etc/sub", 0755)); TRY(setuid(0)); TRY(open("/root/x", O_CREAT | O_WRONLY, 0644)); TRY(open("/home/other/x", O_CREAT | O_WRONLY, 0644));
            { char l2[200]; snprintf(l2, sizeof l2, "%s/hard", home); TRY(link("/etc/passwd", l2)); }
            unlink(mine); _exit(got ? 1 : tries == 20 ? 0 : 97);
        }
        int how; waitpid(k, &how, 0);
        printf(WEXITSTATUS(how) == 0 ? "who: %s got nowhere (20 tries), and wrote in its own folder\n" : "who: %s: status %d\n", argv[2], WEXITSTATUS(how)); return 0;
    }
    puts("usage: who is NAME | count | sound | break HOW | as NAME | owns N | stays N | mend"); return 2;
}
