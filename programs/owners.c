// The numbers in test.py are what Linux prints (docs/users.md). "owners SEED STEPS 0" prints every step, to find the first that differs.
// Random owner, group and mode work as several users; every answer printed, to compare BloodOS with Linux. owners SEED STEPS [FROM]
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
static unsigned long s; static unsigned r(unsigned n) { s = s * 6364136223846793005UL + 1442695040888963407UL; return (s >> 33) % n; }
static unsigned long h = 1469598103934665603UL; static int show; static long step;
static void say(const char *t) { for (const char *c = t; *c; c++) { h ^= (unsigned char)*c; h *= 1099511628211UL; } if (show) fputs(t, stdout); }
int main(int n, char **v) {
    if (n < 3) { puts("usage: owners SEED STEPS [FROM]"); return 2; }
    setvbuf(stdout, 0, _IOLBF, 0); s = atol(v[1]) * 7919 + 13; long steps = atol(v[2]), from = n > 3 ? atol(v[3]) : -1; char t[400], p[80], q[80];
    char top[60]; sprintf(top, "/tmp/own%s", v[1]); umask(0); mkdir(top, 0777); chmod(top, 0777); if (chdir(top)) return 1;
    for (int i = 0; i < 4; i++) { sprintf(p, "d%d", i); mkdir(p, 0777); chown(p, 1000 + i, 1000 + i); }
    for (step = 0; step < steps; step++) {
        show = from >= 0 && step >= from; int fd[2]; if (pipe(fd)) return 1;
        int u = r(6), g = 1000 + r(6), ng = r(4), op = r(12), m = r(4096), deep = r(3), x = r(4), y = r(4), nu = r(7), nw = r(8), um = r(3) ? 022 : r(512); gid_t gs[4]; for (int i = 0; i < 4; i++) gs[i] = 1000 + r(7);
        if (r(3)) m |= 0700; m &= ~01000; int uid = u == 5 ? 0 : 1000 + u; int fileop = deep || r(2);
        if (deep == 2) sprintf(p, "d%d/s%d/f%d", x, y & 1, y >> 1); else if (fileop) sprintf(p, "d%d/f%d", x, y); else sprintf(p, "d%d", x);
        sprintf(q, "d%d/s%d", x, y & 1); int cu = nu == 6 ? -1 : 1000 + nu, cg = nw == 7 ? -1 : 1000 + nw;
        pid_t k = fork(); if (!k) {
            char o[200]; int a = -9, e = 0; if (setgroups(ng, gs) || setgid(u == 5 ? 0 : g) || setuid(uid)) _exit(9); umask(um); errno = 0;
            switch (op) {
                case 0: case 1: a = open(p, O_CREAT | O_RDWR, m); break;
                case 2: a = open(p, O_RDONLY); break;
                case 3: a = open(p, O_WRONLY); break;
                case 4: a = mkdir(q, m); break;
                case 5: case 6: a = chmod(p, m); break;
                case 7: case 8: a = chown(p, cu, cg); break;
                case 9: a = lchown(q, -1, cg); break;
                case 10: a = unlink(p); break;
                case 11: a = chmod(q, m | 0700); break;
            }
            e = a < 0 ? errno : 0; sprintf(o, "%d", a >= 0 ? 0 : e); write(fd[1], o, strlen(o)); _exit(0);
        }
        close(fd[1]); char b[40] = ""; read(fd[0], b, 39); close(fd[0]); waitpid(k, 0, 0); struct stat st, sq; int a = stat(p, &st), c = stat(q, &sq);
        sprintf(t, "%ld: uid %d gid %d +", step, uid, u == 5 ? 0 : g); for (int i = 0; i < ng; i++) sprintf(t + strlen(t), "%d,", gs[i]);
        sprintf(t + strlen(t), " op %d %s %s mode %o own %d:%d umask %o = %s", op, p, q, m, cu, cg, um, b); say(t);
        if (!a) { sprintf(t, " | %o %d:%d", st.st_mode, st.st_uid, st.st_gid); say(t); } if (!c) { sprintf(t, " | %o %d:%d", sq.st_mode, sq.st_uid, sq.st_gid); say(t); } say("\n");
        if (from < 0 && step % 100 == 99) printf("%ld %016lx\n", step, h);
    }
    printf("owners: seed %s %ld steps %016lx\n", v[1], steps, h); return 0;
}
