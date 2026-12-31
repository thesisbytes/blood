// A second, independent check of fork, vfork, exec, wait, pipes and signals to children, written apart from procs.c.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <sys/syscall.h>
extern char **environ;
static int bad, total; static volatile int got; static int global = 7;
static void ok(const char *w, int y) { total++; if (!y) { bad++; printf("procs2: WRONG: %s (errno %d)\n", w, errno); } }
static void on(int s) { got = s; }
static void *spin(void *a) { for (;;) usleep(1000); return 0; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
int main(int c, char **v) {
    setvbuf(stdout, 0, _IONBF, 0);
    if (c > 2 && !strcmp(v[1], "child")) {
        if (!strcmp(v[2], "args")) { printf("%d|%s|%s", c, v[3], getenv("PROCS") ?: "none"); return 5; }
        if (!strcmp(v[2], "fds")) { printf("%d%d", fcntl(20, F_GETFD) >= 0, fcntl(21, F_GETFD) >= 0); return 0; }
        if (!strcmp(v[2], "sleep")) { for (;;) pause(); }
        if (!strcmp(v[2], "cat")) { char b[4096]; long n; while ((n = read(0, b, sizeof b)) > 0) write(1, b, n); return 0; }
        if (!strcmp(v[2], "sig")) { struct sigaction s; sigaction(SIGUSR1, 0, &s); printf("%d", s.sa_handler == SIG_DFL); return 0; }
    }
    const char *me = "/proc/self/exe"; int st, p[2], q[2]; char b[256]; pid_t k; long n;
    // fork: separate memory, right numbers, exit code
    int here = 1; k = fork(); if (!k) { here = 2; global = 9; _exit(getppid() > 0 && getpid() > 0 ? 3 : 4); }
    ok("wait gives the child and its code", waitpid(k, &st, 0) == k && WIFEXITED(st) && WEXITSTATUS(st) == 3); ok("a child's writes stay its own", here == 1 && global == 7);
    ok("no children left", waitpid(-1, &st, 0) == -1 && errno == ECHILD);
    // exec with arguments, environment and a pipe
    pipe(p); k = fork(); if (!k) { dup2(p[1], 1); close(p[0]); close(p[1]); char *a[] = {"x", "child", "args", "two words", 0}, *e[] = {"PROCS=yes", 0}; execve(me, a, e); _exit(99); }
    close(p[1]); n = 0; for (long r; (r = read(p[0], b + n, 200 - n)) > 0;) n += r; b[n] = 0; close(p[0]); waitpid(k, &st, 0); ok("exec passes arguments, environment and output", !strcmp(b, "4|two words|yes") && WEXITSTATUS(st) == 5);
    k = fork(); if (!k) { execl("/no/such", "x", (char *)0); _exit(errno == ENOENT ? 0 : 1); } waitpid(k, &st, 0); ok("exec of a missing file fails and returns", st == 0);
    int f = open("/tmp/procs.txt", O_CREAT | O_WRONLY | O_TRUNC, 0755); write(f, "junk", 4); close(f); k = fork(); if (!k) { execl("/tmp/procs.txt", "x", (char *)0); _exit(errno == ENOEXEC ? 0 : 1); } waitpid(k, &st, 0); ok("exec of junk is ENOEXEC and the caller lives", st == 0);
    // close-on-exec, handlers reset by exec
    dup2(1, 20); dup2(1, 21); fcntl(21, F_SETFD, FD_CLOEXEC); pipe2(p, O_CLOEXEC); k = fork(); if (!k) { dup2(p[1], 1); execl(me, "x", "child", "fds", (char *)0); _exit(99); } close(p[1]); n = read(p[0], b, 9); close(p[0]); waitpid(k, &st, 0); ok("close-on-exec", n == 2 && !memcmp(b, "10", 2));
    signal(SIGUSR1, on); pipe2(p, O_CLOEXEC); k = fork(); if (!k) { dup2(p[1], 1); execl(me, "x", "child", "sig", (char *)0); _exit(99); } close(p[1]); n = read(p[0], b, 9); close(p[0]); waitpid(k, &st, 0); ok("exec resets handlers", n == 1 && b[0] == '1');
    // posix_spawn is what Claude and libc use: clone with CLONE_VM|CLONE_VFORK
    posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa); pipe2(p, O_CLOEXEC); posix_spawn_file_actions_adddup2(&fa, p[1], 1); char *a[] = {"x", "child", "args", "spawned", 0};
    int r = posix_spawn(&k, me, &fa, 0, a, environ); close(p[1]); n = read(p[0], b, 200); b[n > 0 ? n : 0] = 0; close(p[0]); waitpid(k, &st, 0); ok("posix_spawn", r == 0 && !strcmp(b, "4|spawned|none") && WEXITSTATUS(st) == 5);
    ok("posix_spawn reports a missing file", posix_spawn(&k, "/no/such", 0, 0, a, environ) == ENOENT);
    // a megabyte through a child and back, both ends busy
    pipe2(p, O_CLOEXEC); pipe2(q, O_CLOEXEC); k = fork(); if (!k) { dup2(p[0], 0); dup2(q[1], 1); execl(me, "x", "child", "cat", (char *)0); _exit(99); }
    close(p[0]); close(q[1]); pid_t w = fork(); if (!w) { close(q[0]); static char z[1 << 16]; memset(z, 'z', sizeof z); for (int i = 0; i < 16; i++) for (long o = 0; o < sizeof z;) o += write(p[1], z + o, sizeof z - o); _exit(0); }
    close(p[1]); long sum = 0; static char big[1 << 16]; while ((n = read(q[0], big, sizeof big)) > 0) sum += n; close(q[0]); waitpid(k, &st, 0); waitpid(w, &st, 0); ok("a megabyte through cat", sum == 1 << 20);
    signal(SIGPIPE, SIG_IGN); pipe(p); close(p[0]); ok("writing to a closed pipe is EPIPE", write(p[1], "x", 1) == -1 && errno == EPIPE); close(p[1]);
    // signals between programs
    k = fork(); if (!k) { execl(me, "x", "child", "sleep", (char *)0); _exit(99); } usleep(50000); ok("nothing to collect yet", waitpid(k, &st, WNOHANG) == 0); kill(k, SIGTERM); waitpid(k, &st, 0); ok("a killed child says which signal", WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM); ok("kill of a dead one is ESRCH", kill(k, 0) == -1 && errno == ESRCH);
    signal(SIGCHLD, on); got = 0; k = fork(); if (!k) _exit(0); for (int i = 0; i < 200 && got != SIGCHLD; i++) usleep(5000); ok("SIGCHLD arrives", got == SIGCHLD); waitpid(k, &st, 0); signal(SIGCHLD, SIG_DFL);
    k = fork(); if (!k) { *(volatile int *)8 = 1; } waitpid(k, &st, 0); ok("a crash in a child stays there", WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV);
    // process groups, orphans, fork from a program with threads, shared memory
    k = fork(); if (!k) { setpgid(0, 0); if (!fork()) for (;;) pause(); for (;;) pause(); } setpgid(k, k); usleep(50000); kill(-k, SIGKILL); waitpid(k, &st, 0); usleep(20000); ok("killing a group takes the grandchild", WTERMSIG(st) == SIGKILL && kill(-k, 0) == -1 && errno == ESRCH);
    pthread_t t; pthread_create(&t, 0, spin, 0); k = fork(); if (!k) _exit(11); waitpid(k, &st, 0); ok("fork from a program with threads", WEXITSTATUS(st) == 11);
    volatile int *sh = mmap(0, 4096, 3, MAP_SHARED | MAP_ANONYMOUS, -1, 0); k = fork(); if (!k) { sh[0] = 42; _exit(0); } waitpid(k, &st, 0); ok("shared memory is shared", sh[0] == 42);
    f = open("/tmp/procs.txt", O_RDWR | O_TRUNC); k = fork(); if (!k) { write(f, "child", 5); _exit(0); } waitpid(k, &st, 0); write(f, "parent", 6); n = pread(f, b, 99, 0); ok("a shared file position", n == 11 && !memcmp(b, "childparent", 11)); unlink("/tmp/procs.txt");
    // many, and nothing may leak
    double t0 = now(); int fine = 0; for (int i = 0; i < 300; i++) { k = vfork(); if (!k) { execl("/no/such", "x", (char *)0); _exit(i & 127); } if (waitpid(k, &st, 0) == k && WEXITSTATUS(st) == (i & 127)) fine++; } ok("300 quick children", fine == 300);
    printf("procs2: %d of %d right, 300 children in %.2f s\n", total - bad, total, now() - t0); return bad != 0;
}
