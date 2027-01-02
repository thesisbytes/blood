// Groups that count (docs/users.md): a user is in the groups /etc/group lists it in, a folder with the set-group
// bit stays shared, and nobody gets into a group by their own doing.
// Before it, at the prompt: adduser ann, adduser bob, adduser eve, addgroup house, adduser ann house, adduser bob house.
//   grp share        the whole story, as root and as each of the three: "grp: N of N right"
//   grp groups       what groups this process has (used by `share` to see that exec keeps them)
//   grp in USER GRP  whether /etc/group lists USER in GRP: "grp: USER is in GRP" or "is not in"
//   grp held         as root: a new user does not get the number of a removed group that a running program is still in
//   grp long         as root: a group with 900 members is shown, counts, and is still there after the next change
//   grp keep         as root: a shared folder under /home with a file in it; grp kept: after a restart, whether it is as it was
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <grp.h>
#include <sys/stat.h>
#include <sys/wait.h>
static char text[70000];
static long slurp(const char *path) { int f = open(path, O_RDONLY); if (f < 0) return -1; long n = 0, r; while ((r = read(f, text + n, sizeof text - 1 - n)) > 0) n += r; close(f); text[n] = 0; return n; }
// Field `want` (0 name, 2 number, 3 the last) of the line for `name` in `path`; "" if there is none.
static const char *field(const char *path, const char *name, int want) {
    static char out[4200]; out[0] = 0; if (slurp(path) < 0) return out;
    for (char *line = strtok(text, "\n"); line; line = strtok(0, "\n")) {
        char copy[4200]; snprintf(copy, sizeof copy, "%s", line); char *f[8]; int n = 0; for (char *s = copy; n < 8; ) { f[n++] = s; s = strchr(s, ':'); if (!s) break; *s++ = 0; }
        if (n > want && !strcmp(f[0], name)) { snprintf(out, sizeof out, "%s", f[want]); return out; }
    }
    return out;
}
static long id_of(const char *path, const char *name) { const char *s = field(path, name, 2); return *s ? atol(s) : -1; }
static int listed(const char *user, const char *group) { char m[4200]; snprintf(m, sizeof m, ",%s,", field("/etc/group", group, 3)); char u[80]; snprintf(u, sizeof u, ",%s,", user); return strstr(m, u) != 0; }
// Becomes `user`, with the groups the file lists it in if `with`, and runs `what`. Returns what it returned.
static int as(const char *user, int with, int (*what)(void)) {
    long uid = id_of("/etc/passwd", user), house = id_of("/etc/group", "house"); int in = listed(user, "house");
    fflush(stdout); pid_t k = fork();
    if (k == 0) { gid_t g[1] = { house }; if (setgroups(with && in ? 1 : 0, g) || setgid(uid) || setuid(uid)) _exit(99); _exit(what()); }
    int how; waitpid(k, &how, 0); return WEXITSTATUS(how);
}
static long house, ann, bob;
static int count_groups(void) { gid_t g[40]; int n = getgroups(40, g); return n == 1 && g[0] == house ? 1 : n == 0 ? 0 : 50; }
static int ann_makes(void) {
    int ok = 1; struct stat st; umask(002);
    int f = open("/tmp/house/a", O_CREAT | O_WRONLY, 0664); ok &= f >= 0 && write(f, "ann", 3) == 3; close(f);
    ok &= !stat("/tmp/house/a", &st) && st.st_gid == house && st.st_uid == ann;                   // the folder's group, not ann's own
    ok &= !mkdir("/tmp/house/sub", 0775) && !stat("/tmp/house/sub", &st) && st.st_gid == house && (st.st_mode & S_ISGID);   // and a folder carries the bit on
    ok &= count_groups() == 1;
    gid_t zero = 0; ok &= setgroups(1, &zero) == -1 && errno == EPERM;                           // a user may not choose its groups
    ok &= setgroups(0, 0) == -1 && errno == EPERM;
    fflush(stdout); pid_t k = fork(); if (k == 0) _exit(count_groups()); int how; waitpid(k, &how, 0); ok &= WEXITSTATUS(how) == 1;   // fork keeps them
    k = fork(); if (k == 0) { execl("/bin/grp", "grp", "groups", (char *)0); _exit(77); } waitpid(k, &how, 0); ok &= WEXITSTATUS(how) == 1;   // and exec
    f = open("/tmp/mine", O_CREAT | O_WRONLY, 0644); close(f);
    ok &= chown("/tmp/mine", -1, house) == 0 && !stat("/tmp/mine", &st) && st.st_gid == house;   // its own file, to a group it is in
    ok &= chown("/tmp/mine", -1, 0) == -1 && errno == EPERM;                                     // not to one it is not in
    ok &= chown("/tmp/mine", bob, -1) == -1 && errno == EPERM;                                   // and not to somebody else
    ok &= slurp("/proc/self/status") > 0; char want[40]; snprintf(want, sizeof want, "Groups:\t%ld", house); ok &= strstr(text, want) != 0;
    return ok ? 0 : 1;
}
static int bob_shares(void) {
    int ok = 1; char b[8] = ""; int f = open("/tmp/house/a", O_RDWR); ok &= f >= 0 && read(f, b, 3) == 3 && !strcmp(b, "ann") && write(f, "+bob", 4) == 4; close(f);
    f = open("/tmp/house/sub/b", O_CREAT | O_WRONLY, 0664); ok &= f >= 0; close(f); struct stat st; ok &= !stat("/tmp/house/sub/b", &st) && st.st_gid == house && st.st_uid == bob;
    ok &= chown("/tmp/mine", -1, house) == -1 && errno == EPERM;                                 // ann's file is not bob's to give
    return ok ? 0 : 1;
}
static int kept_out(void) {      // eve, or ann without her groups
    int ok = 1; struct stat st;
    ok &= open("/tmp/house/a", O_RDONLY) == -1 && errno == EACCES; ok &= stat("/tmp/house/sub", &st) == -1 && errno == EACCES; ok &= open("/tmp/house/x", O_CREAT | O_WRONLY, 0644) == -1;
    ok &= chown("/tmp/house/a", -1, 1) == -1 && errno == EACCES; ok &= chown("/tmp/house/none", -1, 1) == -1 && errno == EACCES;   // and not told which names are there
    ok &= count_groups() == 0;
    return ok ? 0 : 1;
}
static int eve_bit(void) {       // a folder all may write, with the set-group bit: what eve makes there is the house's, and may not carry the bit
    int ok = 1; struct stat st; umask(0);
    int f = open("/tmp/open/e", O_CREAT | O_WRONLY, 02755); ok &= f >= 0; close(f);
    ok &= !stat("/tmp/open/e", &st) && st.st_gid == house && !(st.st_mode & S_ISGID);
    ok &= chmod("/tmp/open/e", 02755) == 0 && !stat("/tmp/open/e", &st) && !(st.st_mode & S_ISGID) && (st.st_mode & 0777) == 0755;
    ok &= fchmod(f = open("/tmp/open/e", O_RDONLY), 02755) == 0 && !stat("/tmp/open/e", &st) && !(st.st_mode & S_ISGID); close(f);
    ok &= !mkdir("/tmp/evedir", 0755) && chown("/tmp/evedir", -1, house) == -1 && errno == EPERM && chmod("/tmp/evedir", 02755) == 0 && !stat("/tmp/evedir", &st) && (st.st_mode & S_ISGID) && st.st_gid != house;
    return ok ? 0 : 1;
}
static int ann_keeps(void) { int d = open("/home/shared/kept", O_CREAT | O_WRONLY, 0660); if (d < 0) return 1; close(d); return 0; }
// One of the four commands, as the shell's scripts give it: "+group NAME" and so on.
static int tell(const char *what) { int f = open("/proc/services", O_RDWR); if (f < 0) return 0; int ok = write(f, what, strlen(what)) == (long)strlen(what); close(f); return ok; }
int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    const char *cmd = argc > 1 ? argv[1] : "";
    house = id_of("/etc/group", "house"); ann = id_of("/etc/passwd", "ann"); bob = id_of("/etc/passwd", "bob");
    if (!strcmp(cmd, "groups")) { gid_t g[40]; int n = getgroups(40, g); printf("grp: %d groups:", n); for (int i = 0; i < n; i++) printf(" %d", (int)g[i]); puts(""); return n == 1 && g[0] == house ? 1 : n == 0 ? 0 : 50; }
    if (!strcmp(cmd, "in") && argc > 3) { printf("grp: %s %s %s\n", argv[2], listed(argv[2], argv[3]) ? "is in" : "is not in", argv[3]); return 0; }
    if (!strcmp(cmd, "keep")) {
        mkdir("/home/shared", 0755); int ok = !chown("/home/shared", 0, house) && !chmod("/home/shared", 02770);
        ok = ok && as("ann", 1, ann_keeps) == 0;
        int d = open("/home/shared", O_RDONLY); ok = ok && fsync(d) == 0; close(d); printf("grp: shared folder %s\n", ok ? "made and synced" : "FAILED"); return !ok;
    }
    if (!strcmp(cmd, "kept")) {
        struct stat a, b; int ok = !stat("/home/shared", &a) && !stat("/home/shared/kept", &b) && a.st_gid == house && (a.st_mode & 07777) == 02770 && b.st_gid == house && b.st_uid == ann;
        printf(ok ? "grp: the shared folder is as it was: its group, its bit, and ann's file of the group\n" : "grp: NOT AS IT WAS: folder %o group %d, file user %d group %d\n", a.st_mode & 07777, (int)a.st_gid, (int)b.st_uid, (int)b.st_gid); return !ok;
    }
    if (!strcmp(cmd, "held")) {
        tell("+group gone"); gid_t gone = id_of("/etc/group", "gone"); int go[2], up[2]; if (pipe(go) || pipe(up)) return 1;
        pid_t k = fork(); if (k == 0) { char c; close(go[1]); if (setgroups(1, &gone) || write(up[1], "x", 1) != 1) _exit(1); _exit(read(go[0], &c, 1) != 0); }
        char c; int ok = (int)gone > 0 && read(up[0], &c, 1) == 1 && tell("-group gone") && id_of("/etc/group", "gone") == -1 && tell("+user late");
        long late = id_of("/etc/passwd", "late"); close(go[1]); waitpid(k, 0, 0); tell("-user late");
        if (ok && late > 0 && late != (long)gone) puts("grp: the number of a removed group stays its program's"); else printf("grp: WRONG: group %d was removed, and the new user is %ld\n", (int)gone, late); return 0;
    }
    if (!strcmp(cmd, "long")) {
        static char line[9000]; int n = sprintf(line, "crowd:x:3000:"); for (int i = 0; i < 900; i++) n += sprintf(line + n, "member%d,", i); n += sprintf(line + n, "ann\n");
        int f = open("/etc/group", O_WRONLY | O_APPEND); int ok = f >= 0 && write(f, line, n) == n; close(f); line[n - 1] = 0; ok = ok && slurp("/etc/group") > n && strstr(text, line); int before = ok;
        ok = ok && tell("+group after") && slurp("/etc/group") > n && strstr(text, line) && strstr(text, "after:x:"); tell("-group after"); tell("-group crowd");
        printf(ok ? "grp: 900 members are shown and stay\n" : "grp: WRONG: the long line is %s\n", before ? "gone after a change" : "not shown"); return 0;
    }
    if (!strcmp(cmd, "share")) {
        if (house < 0 || ann < 0 || bob < 0 || id_of("/etc/passwd", "eve") < 0) { puts("grp: first adduser ann, bob, eve; addgroup house; adduser ann house; adduser bob house"); return 1; }
        int right = 0, all = 0; struct stat st;
        #define CHECK(what, ok) do { all++; if (ok) right++; else printf("grp: WRONG: %s\n", what); } while (0)
        mkdir("/tmp/house", 0755); chown("/tmp/house", 0, house); chmod("/tmp/house", 02770); mkdir("/tmp/open", 0755); chown("/tmp/open", 0, house); chmod("/tmp/open", 03777);
        CHECK("root's folder has the bit and the group", !stat("/tmp/house", &st) && (st.st_mode & 07777) == 02770 && st.st_gid == house);
        CHECK("ann, in the house: makes files of the house, may not choose her groups, keeps them over fork and exec, gives her file to her group only", as("ann", 1, ann_makes) == 0);
        CHECK("bob, in the house: reads and writes what ann made", as("bob", 1, bob_shares) == 0);
        CHECK("eve, not in the house: kept out", as("eve", 1, kept_out) == 0);
        CHECK("ann without her groups: kept out", as("ann", 0, kept_out) == 0);
        CHECK("eve in a folder all may write: the house's group, never its bit", as("eve", 1, eve_bit) == 0);
        static gid_t many[1025]; for (int i = 0; i < 1025; i++) many[i] = 2000 + i;
        CHECK("1025 groups are too many, 1024 are not", setgroups(1025, many) == -1 && errno == EINVAL && setgroups(1024, many) == 0 && getgroups(0, 0) == 1024 && getgroups(5, many) == -1 && errno == EINVAL && setgroups(0, 0) == 0 && getgroups(0, 0) == 0);
        printf("grp: %d of %d right\n", right, all); return right != all;
    }
    puts("usage: grp share | groups | in USER GRP | held | long | keep | kept"); return 2;
}
