// File locks, checked the same way on Linux and on BloodOS: fcntl locks by process and by open file, and flock.
//   locks            runs every check; "locks: N/N passed" at the end
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/file.h>
#include <sys/wait.h>
static int passed, total; static char name[64];
static void check(const char *what, int ok) { total++; if (ok) passed++; else printf("locks: FAILED: %s (errno %d)\n", what, errno); }
static int lk(int fd, int cmd, int type, long start, long len) { struct flock l = { .l_type = type, .l_whence = SEEK_SET, .l_start = start, .l_len = len }; return fcntl(fd, cmd, &l); }
// What a child sees: runs `f` in a child and gives back its answer (0 to 255).
static int child(int (*f)(void)) { fflush(stdout); pid_t k = fork(); if (k == 0) _exit(f()); int st; waitpid(k, &st, 0); return WIFEXITED(st) ? WEXITSTATUS(st) : 255; }
static int op(int flags) { return open(name, flags); }
static int c_try_w(void) { int f = op(O_RDWR); return lk(f, F_SETLK, F_WRLCK, 0, 10) == -1 && errno == EAGAIN; }
static int c_try_r(void) { int f = op(O_RDWR); return lk(f, F_SETLK, F_RDLCK, 0, 10) == 0; }
static pid_t parent;
static int c_get(void) { int f = op(O_RDWR); struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = 0, .l_len = 0 }; if (fcntl(f, F_GETLK, &l)) return 0;
    return l.l_type == F_WRLCK && l.l_pid == parent && l.l_start == 2 && l.l_len == 8 && l.l_whence == SEEK_SET; }
static int c_ranges(void) { int f = op(O_RDWR); return lk(f, F_SETLK, F_WRLCK, 10, 10) == 0 && lk(f, F_SETLK, F_WRLCK, 5, 10) == -1 && lk(f, F_SETLK, F_WRLCK, 3, 3) == 0 && lk(f, F_SETLK, F_WRLCK, 0, 3) == -1 && lk(f, F_SETLK, F_WRLCK, 6, 1) == -1; }
static int c_free(void) { int f = op(O_RDWR); struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET }; return lk(f, F_SETLK, F_WRLCK, 0, 0) == 0 && fcntl(f, F_GETLK, &l) == 0 && l.l_type == F_UNLCK; }
static int c_lock_and_go(void) { int f = op(O_RDWR); return lk(f, F_SETLK, F_WRLCK, 0, 0) == 0; }
static int held;   // a number the parent holds, inherited by the child
static int c_not_mine(void) { struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET }; return fcntl(held, F_GETLK, &l) == 0 && l.l_type == F_WRLCK && l.l_pid == parent && lk(held, F_SETLK, F_WRLCK, 0, 1) == -1; }
static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static int c_wait(void) { int f = op(O_RDWR); long t = now_ms(); int r = lk(f, F_SETLKW, F_WRLCK, 0, 10); return r == 0 && now_ms() - t >= 150; }
static void on_alarm(int s) { (void)s; }
static int c_interrupted(void) { int f = op(O_RDWR); struct sigaction a = { .sa_handler = on_alarm }; sigaction(SIGALRM, &a, 0); alarm(1); return lk(f, F_SETLKW, F_WRLCK, 0, 10) == -1 && errno == EINTR; }
static int c_ofd_other(void) { int f = op(O_RDWR); struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET }; int g = fcntl(f, F_OFD_GETLK, &l);
    return lk(f, F_OFD_SETLK, F_WRLCK, 0, 10) == -1 && errno == EAGAIN && g == 0 && l.l_type == F_WRLCK && l.l_pid == -1 && lk(f, F_SETLK, F_WRLCK, 0, 10) == -1; }
static int c_ofd_shared(void) { return lk(held, F_OFD_SETLK, F_WRLCK, 0, 10) == 0 && lk(held, F_OFD_SETLK, F_UNLCK, 0, 5) == 0; }
static int c_ofd_half(void) { int f = op(O_RDWR); return lk(f, F_OFD_SETLK, F_WRLCK, 0, 5) == 0 && lk(f, F_OFD_SETLK, F_WRLCK, 5, 5) == -1; }
static int c_flock_busy(void) { int f = op(O_RDWR); return flock(f, LOCK_EX | LOCK_NB) == -1 && errno == EWOULDBLOCK && flock(f, LOCK_SH | LOCK_NB) == -1 && lk(f, F_SETLK, F_WRLCK, 0, 0) == 0; }
static int c_flock_shared(void) { int f = op(O_RDWR); return flock(f, LOCK_SH | LOCK_NB) == 0 && flock(f, LOCK_EX | LOCK_NB) == -1; }
static int c_flock_unlock(void) { return flock(held, LOCK_UN) == 0; }
static int c_flock_free(void) { int f = op(O_RDWR); return flock(f, LOCK_EX | LOCK_NB) == 0; }
int main(void) {
    setvbuf(stdout, 0, _IONBF, 0); parent = getpid();
    snprintf(name, sizeof name, "/tmp/locks.%d", (int)getpid());
    int f = open(name, O_CREAT | O_RDWR | O_TRUNC, 0644); if (f < 0 || write(f, "0123456789012345678901234567890123456789", 40) != 40) { puts("locks: cannot make the file"); return 1; }
    // fcntl, by process
    check("a write lock", lk(f, F_SETLK, F_WRLCK, 0, 10) == 0);
    check("another process cannot take it", child(c_try_w));
    check("nor read under it", !child(c_try_r));
    check("write turned into read: others may read, not write", lk(f, F_SETLK, F_RDLCK, 0, 10) == 0 && child(c_try_r) && child(c_try_w));
    check("a lock is not in its holder's own way", lk(f, F_SETLK, F_WRLCK, 2, 8) == 0 && lk(f, F_SETLK, F_UNLCK, 0, 2) == 0);
    check("F_GETLK names the lock and its holder", child(c_get));
    check("unlocking a piece splits a lock", lk(f, F_SETLK, F_WRLCK, 0, 10) == 0 && lk(f, F_SETLK, F_UNLCK, 3, 3) == 0 && child(c_ranges));
    held = f; check("a child does not inherit them", lk(f, F_SETLK, F_WRLCK, 0, 0) == 0 && child(c_not_mine));
    int g = op(O_RDONLY); close(g);
    check("closing any number for the file drops them all", child(c_free));
    check("a process that ends lets go", child(c_lock_and_go) && lk(f, F_SETLK, F_WRLCK, 0, 0) == 0);
    int ro = op(O_RDONLY), wo = op(O_WRONLY);
    check("a write lock wants a file open for writing, a read lock one for reading", lk(ro, F_SETLK, F_WRLCK, 100, 1) == -1 && errno == EBADF && lk(wo, F_SETLK, F_RDLCK, 100, 1) == -1 && errno == EBADF);
    close(ro); close(wo);   // which also dropped this process's locks on the file
    struct flock odd = { .l_type = F_WRLCK, .l_whence = SEEK_END, .l_start = -10, .l_len = -5 };
    check("from the end, backwards", fcntl(f, F_SETLK, &odd) == 0 && lk(f, F_GETLK, F_WRLCK, 0, 0) == 0);
    struct flock bad = { .l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = -1 };
    check("before the start of the file is refused", fcntl(f, F_SETLK, &bad) == -1 && errno == EINVAL && lk(f, F_SETLK, 7, 0, 1) == -1 && errno == EINVAL);
    lk(f, F_SETLK, F_UNLCK, 0, 0);
    // waiting
    check("a lock", lk(f, F_SETLK, F_WRLCK, 0, 10) == 0);
    fflush(stdout); pid_t k = fork(); if (k == 0) _exit(c_wait()); usleep(250000); lk(f, F_SETLK, F_UNLCK, 0, 10); int st; waitpid(k, &st, 0);
    check("F_SETLKW waits until the lock is let go", WIFEXITED(st) && WEXITSTATUS(st) == 1);
    lk(f, F_SETLK, F_WRLCK, 0, 10);
    check("a signal ends the wait with EINTR", child(c_interrupted));
    // two that wait for each other: the parent holds bytes 0 to 9, the child 20 to 29; the child waits for the parent's, then the parent asks for the child's
    int go[2]; pipe(go); fflush(stdout); k = fork();
    if (k == 0) { int h = op(O_RDWR); lk(h, F_SETLK, F_WRLCK, 20, 10); write(go[1], "x", 1); int r = lk(h, F_SETLKW, F_WRLCK, 0, 10); _exit(r == 0 ? 1 : errno == EDEADLK ? 2 : 3); }
    char c; read(go[0], &c, 1); usleep(250000);
    int dead = lk(f, F_SETLKW, F_WRLCK, 20, 10) == -1 && errno == EDEADLK; lk(f, F_SETLK, F_UNLCK, 0, 0); waitpid(k, &st, 0);
    check("two waiting for each other: the second is told EDEADLK, the first gets its lock", dead && WIFEXITED(st) && WEXITSTATUS(st) == 1);
    // fcntl, by open file
    int a = op(O_RDWR), b = op(O_RDWR), a2 = dup(a);
    struct flock withpid = { .l_type = F_WRLCK, .l_whence = SEEK_SET, .l_len = 1, .l_pid = 1 };
    check("an open-file lock wants l_pid 0", fcntl(a, F_OFD_SETLK, &withpid) == -1 && errno == EINVAL);
    check("an open-file lock is in the way of another open file in the same process", lk(a, F_OFD_SETLK, F_WRLCK, 0, 10) == 0 && lk(b, F_OFD_SETLK, F_WRLCK, 0, 10) == -1 && errno == EAGAIN);
    check("and of other processes, and of process locks", child(c_ofd_other));
    check("a copy of the number shares it", lk(a2, F_OFD_SETLK, F_WRLCK, 0, 10) == 0);
    held = a; check("so does a child", child(c_ofd_shared));
    check("what the child let go is free, the rest is not", child(c_ofd_half));
    close(a); check("closing one of two numbers keeps it", lk(b, F_OFD_SETLK, F_WRLCK, 5, 5) == -1);
    close(a2); check("closing the last lets go", lk(b, F_OFD_SETLK, F_WRLCK, 5, 5) == 0);
    close(b);
    // flock
    a = op(O_RDWR); b = op(O_RDWR);
    check("flock: alone", flock(a, LOCK_EX) == 0 && flock(b, LOCK_EX | LOCK_NB) == -1 && errno == EWOULDBLOCK);
    check("flock: in the way of other processes, and no business of fcntl's", child(c_flock_busy));
    check("flock: shared by many, alone by none", flock(a, LOCK_SH) == 0 && flock(b, LOCK_SH | LOCK_NB) == 0 && child(c_flock_shared));
    flock(b, LOCK_UN); flock(a, LOCK_EX);
    held = a; check("flock: a child holds the same lock, and can let it go for both", child(c_flock_unlock) && child(c_flock_free));
    check("flock: what it is asked must make sense", flock(a, 16) == -1 && errno == EINVAL && flock(99, LOCK_EX) == -1 && errno == EBADF);
    flock(a, LOCK_EX); close(a); check("flock: closing lets go", flock(b, LOCK_EX | LOCK_NB) == 0);
    close(b); close(f); unlink(name);
    printf("locks: %d/%d passed\n", passed, total); return passed != total;
}
