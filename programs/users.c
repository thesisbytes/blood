// Users, file owners and chroot: what a server relies on when it drops its powers. Run as root.
// Passes on Linux (as root) and on BloodOS. It touches only a folder of its own under /tmp, signals only
// its own children, and asks about its parent with signal 0, which sends nothing.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <netinet/in.h>

static int total, bad;
static void check(const char *what, int ok) { total++; if (!ok) { bad++; printf("users: FAILED: %s (errno %d)\n", what, errno); } }
static char D[64];
static const char *in(const char *name) { static char b[4][128]; static int i; i = (i + 1) % 4; snprintf(b[i], 128, "%s/%s", D, name); return b[i]; }
static void put(const char *path, int mode) { int f = open(path, O_CREAT | O_WRONLY | O_TRUNC, mode); write(f, "s", 1); fchmod(f, mode); close(f); }
static int denied(long r) { return r == -1 && (errno == EACCES || errno == EPERM); }

static int powerless(void) {
    check("dropping to a user", setgid(1000) == 0 && setuid(1000) == 0 && getuid() == 1000 && geteuid() == 1000 && getgid() == 1000);
    check("no way back to root", denied(setuid(0)) && denied(seteuid(0)) && denied(setresuid(0, 0, 0)) && denied(setreuid(0, 0)) && denied(setgid(0)) && geteuid() == 1000);
    check("root's private file cannot be read", denied(open(in("secret"), O_RDONLY)));
    char c = 0; int f = open(in("public"), O_RDONLY);
    check("a world-readable file can", f >= 0 && read(f, &c, 1) == 1 && c == 's'); close(f);
    check("but not written or cut short", denied(open(in("public"), O_WRONLY)) && denied(open(in("public"), O_RDWR | O_TRUNC)) && denied(truncate(in("public"), 0)));
    check("nothing can be made in root's folder", denied(open(in("new"), O_CREAT | O_WRONLY, 0644)) && denied(mkdir(in("newdir"), 0755)) && denied(symlink("x", in("newlink"))));
    check("or removed from it, or renamed in it", denied(unlink(in("public"))) && denied(rename(in("public"), in("mine"))) && denied(rmdir(in("private"))));
    check("modes and owners are not the user's to change", denied(chmod(in("public"), 0777)) && denied(chown(in("public"), 1000, 1000)));
    check("a folder closed to others hides what is in it", denied(open(in("private/f"), O_RDONLY)) && denied(access(in("private/f"), F_OK)));
    struct stat st; check("stat shows who owns what", stat(in("secret"), &st) == 0 && st.st_uid == 0 && (st.st_mode & 0777) == 0600);
    f = open(in("drop/mine"), O_CREAT | O_WRONLY, 0644);
    check("a shared folder takes the user's file, and it is the user's", f >= 0 && fstat(f, &st) == 0 && st.st_uid == 1000); close(f);
    check("in a sticky folder, root's file stays", denied(unlink(in("drop/roots"))) && denied(rename(in("drop/mine"), in("drop/roots"))));
    check("the user's own file can go", unlink(in("drop/mine")) == 0);
    check("chroot is root's", denied(chroot(in("jail"))));
    int s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons(81);
    check("ports under 1024 are root's", s < 0 || denied(bind(s, (struct sockaddr *)&a, sizeof a))); if (s >= 0) close(s);
    check("root's process cannot be signalled", denied(kill(getppid(), 0)));
    pid_t k = fork(); if (k == 0) { for (;;) pause(); }
    int w; check("the user's own can", kill(k, SIGKILL) == 0 && waitpid(k, &w, 0) == k && WTERMSIG(w) == SIGKILL);
    return bad;
}

static int jailed(void) {
    char b[128];
    check("chroot, as root", chroot(in("jail")) == 0 && chdir("/") == 0);
    int f = open("/in", O_RDONLY); check("what is inside is there", f >= 0); close(f);
    check("what is outside is not", open("/etc/passwd", O_RDONLY) == -1 && errno == ENOENT && open(D, O_RDONLY) == -1);
    check("dot-dot stops at the top", open("../../../../etc/passwd", O_RDONLY) == -1 && chdir("..") == 0 && getcwd(b, sizeof b) && !strcmp(b, "/"));
    check("a link pointing outside leads nowhere", open("/out/passwd", O_RDONLY) == -1 && errno == ENOENT);
    check("and dropping powers inside leaves nothing to do", setgid(1000) == 0 && setuid(1000) == 0 && denied(open("/x", O_CREAT | O_WRONLY, 0644)) && denied(unlink("/in")) && denied(chroot("/")));
    return bad;
}

int main(void) {
    setvbuf(stdout, 0, _IONBF, 0);
    if (geteuid() != 0) { puts("users: run me as root"); return 2; }
    umask(0);
    snprintf(D, sizeof D, "/tmp/users.%d", (int)getpid());
    mkdir(D, 0755); mkdir(in("private"), 0700); mkdir(in("drop"), 01777); chmod(in("drop"), 01777); mkdir(in("jail"), 0755);
    put(in("secret"), 0600); put(in("public"), 0644); put(in("private/f"), 0644); put(in("drop/roots"), 0644); put(in("jail/in"), 0644);
    symlink("/etc", in("jail/out"));
    int st, failed = 0, checks = 0;
    for (int part = 0; part < 2; part++) {
        int pp[2]; pipe(pp);
        pid_t c = fork();
        if (c == 0) { int b = part == 0 ? powerless() : jailed(); write(pp[1], &total, sizeof total); _exit(b); }
        close(pp[1]); int n = 0; read(pp[0], &n, sizeof n); close(pp[0]); checks += n;
        waitpid(c, &st, 0); failed += WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    }
    unlink(in("jail/out")); unlink(in("jail/in")); rmdir(in("jail")); unlink(in("drop/roots")); rmdir(in("drop"));
    unlink(in("private/f")); rmdir(in("private")); unlink(in("secret")); unlink(in("public")); rmdir(D);
    printf("users: %d/%d passed\n", checks - failed, checks);
    return failed != 0;
}
