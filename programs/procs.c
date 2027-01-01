// Processes: fork, vfork, exec, wait, pipes between them, signals between them, groups, shared memory.
// `procs` runs the checks; `procs echo ...` is what its children exec.
// Every signal here goes to a child this program made itself, never to another process.
#define _GNU_SOURCE
#include <stdio.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <pthread.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/epoll.h>
#include <sys/utsname.h>
#include <sys/syscall.h>

extern char **environ;
static int total, bad;
static void check(const char *what, int ok) { total++; if (!ok) { bad++; printf("procs: FAILED: %s (errno %d)\n", what, errno); } }
static volatile int chld;
static void on_chld(int s) { (void)s; chld++; }
static void *spin(void *a) { for (;;) usleep(1000); return a; }

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "echo")) {      // child: report what exec handed over
        printf("%s|%s|%s|%d\n", argc > 2 ? argv[2] : "", getenv("PROCS_VAR") ? getenv("PROCS_VAR") : "", fcntl(9, F_GETFD) == -1 ? "closed" : "open",
               signal(SIGUSR1, SIG_DFL) == SIG_DFL);
        return 7;
    }
    if (argc > 1 && !strcmp(argv[1], "after9")) {    // nothing may run after a fatal signal
        kill(getpid(), SIGKILL); puts("procs: STILL RUNNING after signal 9"); return 1;
    }
    if (argc > 1 && !strcmp(argv[1], "strangers")) { // signals to processes that are not ours; only safe inside BloodOS
        struct utsname u; uname(&u);
        if (!strstr(u.release, "blood")) { puts("procs: strangers runs only inside BloodOS"); return 2; }
        int r1 = kill(1, SIGTERM), e1 = errno, r2 = syscall(SYS_tkill, 0, SIGTERM), e2 = errno, r3 = kill(54321, SIGTERM), e3 = errno;
        printf("procs: strangers %s\n", r1 == -1 && (e1 == ESRCH || e1 == EPERM) && r2 == -1 && e2 == EINVAL && r3 == -1 && e3 == ESRCH ? "refused" : "WRONG");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "junk")) {      // files that claim to be programs; each exec must fail, nothing may crash
        struct { const char *what; unsigned long vaddr, filesz, memsz, off; int script; } cases[] = {
            {"script line that is not text", 0, 0, 0, 0, 1}, {"memory size of all ones", 0x400000, 64, ~0ul, 0, 0},
            {"address at the very top", -4096ul, 64, 64, 0, 0}, {"file size past the end", 0x400000, 1 << 20, 1 << 20, 0, 0},
            {"offset past the end", 0x400000, 16, 16, 1ul << 40, 0}, {"offset and address out of step", 0x400123, 16, 16, 0, 0},
        };
        int refused = 0, n = sizeof cases / sizeof *cases;
        for (int i = 0; i < n; i++) {
            char name[64]; snprintf(name, sizeof name, "/tmp/procs.junk.%d.%d", (int)getpid(), i);
            int f = open(name, O_CREAT | O_WRONLY | O_TRUNC, 0755);
            if (cases[i].script) write(f, "#!/\x80\n", 5);
            else {
                unsigned char h[120] = {0x7f, 'E', 'L', 'F', 2, 1, 1}; unsigned long *q = (unsigned long *)h;
                h[16] = 2; h[18] = 62; h[20] = 1; q[3] = 0x400078; q[4] = 64; h[52] = 64; h[54] = 56; h[56] = 1;
                unsigned int *ph = (unsigned int *)(h + 64); ph[0] = 1; ph[1] = 5;
                q[9] = cases[i].off; q[10] = q[11] = cases[i].vaddr; q[12] = cases[i].filesz; q[13] = cases[i].memsz; q[14] = 4096;
                write(f, h, sizeof h);
            }
            close(f);
            pid_t k = fork(); if (k == 0) { char *av[] = {name, 0}; execve(name, av, environ); _exit(errno == ENOEXEC || errno == ENOENT || errno == ENOMEM || errno == EINVAL ? 0 : 1); }
            int s = -1; waitpid(k, &s, 0); unlink(name);
            // Linux lets a few of these start and then kills them; either way nothing but the child may be hurt.
            if ((WIFEXITED(s) && WEXITSTATUS(s) == 0) || WIFSIGNALED(s)) refused++; else printf("procs: junk WRONG: %s\n", cases[i].what);
        }
        printf("procs: junk %d/%d refused\n", refused, n); return refused != n;
    }
    if (argc > 1) return 0;
    int st, p[2], q[2]; pid_t c; char buf[256]; static char big[1 << 20], back[1 << 20];
    char junkname[64], posname[64];
    snprintf(junkname, sizeof junkname, "/tmp/procs.junk.%d", (int)getpid());
    snprintf(posname, sizeof posname, "/tmp/procs.pos.%d", (int)getpid());

    // fork: the child has its own copy of memory, and its exit code comes back.
    volatile int mine = 1; c = fork();
    if (c == 0) { mine = 2; _exit(mine + 40); }
    check("fork returns a child", c > 0);
    check("waitpid returns it", waitpid(c, &st, 0) == c && WIFEXITED(st) && WEXITSTATUS(st) == 42);
    check("fork copies memory", mine == 1);
    check("no children left", waitpid(-1, &st, 0) == -1 && errno == ECHILD);

    // exec: arguments, environment, close-on-exec, handlers reset.
    check("pipe", pipe(p) == 0);
    signal(SIGUSR1, on_chld); dup2(1, 9); fcntl(9, F_SETFD, FD_CLOEXEC); setenv("PROCS_VAR", "kept", 1);
    c = fork();
    if (c == 0) { dup2(p[1], 1); char *av[] = {argv[0], "echo", "arg one", 0}; execve("/proc/self/exe", av, environ); _exit(99); }
    close(p[1]); long n = read(p[0], buf, sizeof buf - 1); buf[n > 0 ? n : 0] = 0; close(p[0]); waitpid(c, &st, 0);
    check("exec passes arguments, environment, closes marked files, resets handlers", !strcmp(buf, "arg one|kept|closed|1\n") && WEXITSTATUS(st) == 7);
    close(9); signal(SIGUSR1, SIG_DFL);
    c = fork(); if (c == 0) { execl("/no/such/program", "x", (char *)0); _exit(errno == ENOENT ? 3 : 4); }
    waitpid(c, &st, 0); check("exec of a missing program fails and the child carries on", WEXITSTATUS(st) == 3);
    int junk = open(junkname, O_CREAT | O_WRONLY | O_TRUNC, 0755); write(junk, "not a program", 13); close(junk);
    c = fork(); if (c == 0) { char *av[] = {"junk", 0}; execve(junkname, av, environ); _exit(errno == ENOEXEC ? 5 : 6); }
    waitpid(c, &st, 0); check("exec of a non-program says ENOEXEC", WEXITSTATUS(st) == 5); unlink(junkname);

    // posix_spawn (clone with shared memory and its own stack).
    char *sv[] = {argv[0], "echo", "spawned", 0}; pid_t sp = 0;
    int devnull = open("/dev/null", O_WRONLY); posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa); posix_spawn_file_actions_adddup2(&fa, devnull, 1);
    check("posix_spawn", posix_spawn(&sp, "/proc/self/exe", &fa, 0, sv, environ) == 0 && waitpid(sp, &st, 0) == sp && WEXITSTATUS(st) == 7);
    close(devnull);

    // A megabyte down one pipe and back up another, through a child.
    for (int i = 0; i < 1 << 20; i++) big[i] = (char)(i * 7 + i / 255);
    pipe(p); pipe(q); c = fork();
    if (c == 0) { close(p[1]); close(q[0]); char t[4096]; long k; while ((k = read(p[0], t, sizeof t)) > 0) { long o = 0; while (o < k) o += write(q[1], t + o, k - o); } _exit(0); }
    close(p[0]); close(q[1]); fcntl(p[1], F_SETFL, O_NONBLOCK); fcntl(q[0], F_SETFL, O_NONBLOCK);
    long sent = 0, got = 0;
    while (got < 1 << 20) {
        long w = sent < 1 << 20 ? write(p[1], big + sent, (1 << 20) - sent) : 0; if (w > 0) sent += w;
        if (sent == 1 << 20 && p[1] >= 0) { close(p[1]); p[1] = -1; }
        long r = read(q[0], back + got, (1 << 20) - got); if (r > 0) got += r; else if (r == 0) break; else usleep(200);
    }
    waitpid(c, &st, 0); check("a megabyte through two pipes and a child", got == 1 << 20 && !memcmp(big, back, 1 << 20)); close(q[0]);

    // Writing to a pipe whose reader is gone.
    signal(SIGPIPE, SIG_IGN); pipe(p); close(p[0]);
    check("EPIPE when the reader is gone", write(p[1], "x", 1) == -1 && errno == EPIPE); close(p[1]);
    signal(SIGPIPE, SIG_DFL); c = fork();
    if (c == 0) { pipe(p); close(p[0]); write(p[1], "x", 1); _exit(0); }
    waitpid(c, &st, 0); check("SIGPIPE ends a program that does not handle it", WIFSIGNALED(st) && WTERMSIG(st) == SIGPIPE);

    // waitpid without waiting, a signal to our own child, SIGCHLD.
    struct sigaction sa = {0}; sa.sa_handler = on_chld; sigaction(SIGCHLD, &sa, 0); chld = 0;
    c = fork(); if (c == 0) { for (;;) pause(); }
    check("WNOHANG while the child runs", waitpid(c, &st, WNOHANG) == 0);
    check("kill reaches the child", c > 0 && kill(c, SIGTERM) == 0 && waitpid(c, &st, 0) == c && WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM);
    check("SIGCHLD arrived", chld >= 1);
    // Signal 0 only asks "is it there?" and sends nothing.
    check("a reaped child is no longer there", c > 0 && kill(c, 0) == -1 && errno == ESRCH);
    signal(SIGCHLD, SIG_DFL);

    // Process groups: a signal to the children's own group reaches both and not us.
    pid_t a = fork(); if (a == 0) { setpgid(0, 0); for (;;) pause(); }
    pid_t b = -1; int grouped = 0;
    if (a > 0) {
        setpgid(a, a); b = fork(); if (b == 0) { setpgid(0, a); for (;;) pause(); }
        if (b > 0) setpgid(b, a);
        grouped = b > 0 && getpgid(a) == a && getpgid(b) == a && getpgrp() != a;
        if (grouped) grouped = kill(-a, SIGKILL) == 0;          // only ever our own two children
        else { kill(a, SIGKILL); if (b > 0) kill(b, SIGKILL); }
        grouped = grouped && waitpid(a, &st, 0) == a && WTERMSIG(st) == SIGKILL && waitpid(b, &st, 0) == b && WTERMSIG(st) == SIGKILL;
    }
    check("process groups", grouped);

    // fork from a program with other threads: the child has only the thread that forked.
    pthread_t th; pthread_create(&th, 0, spin, 0); c = fork();
    if (c == 0) { usleep(20000); _exit(11); }
    check("fork with threads running", waitpid(c, &st, 0) == c && WEXITSTATUS(st) == 11);

    // Shared anonymous memory is the same memory in the child; private memory is not.
    int *shared = mmap(0, 8192, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0), *priv = mmap(0, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    shared[0] = 1; priv[0] = 1; c = fork(); if (c == 0) { shared[0] = 5; shared[1500] = 6; priv[0] = 5; _exit(0); }
    waitpid(c, &st, 0); check("shared anonymous memory", shared[0] == 5 && shared[1500] == 6 && priv[0] == 1);

    // A file position is shared with the child, as shells rely on.
    int f = open(posname, O_CREAT | O_RDWR | O_TRUNC, 0644); write(f, "abcdef", 6); lseek(f, 0, SEEK_SET);
    c = fork(); if (c == 0) { char two[2]; read(f, two, 2); _exit(0); }
    waitpid(c, &st, 0); char one = 0; read(f, &one, 1); check("shared file position", one == 'c'); close(f); unlink(posname);

    // A child closing its copy of a watched file must not stop the parent's epoll from watching it.
    int ep = epoll_create1(EPOLL_CLOEXEC); pipe(p); struct epoll_event ev = {.events = EPOLLIN, .data.u32 = 77}, out;
    epoll_ctl(ep, EPOLL_CTL_ADD, p[0], &ev); c = fork(); if (c == 0) { close(p[0]); close(ep); _exit(0); }
    waitpid(c, &st, 0); write(p[1], "x", 1);
    check("epoll still watches after a child closed its copy", epoll_wait(ep, &out, 1, 1000) == 1 && out.data.u32 == 77);
    close(ep); close(p[0]); close(p[1]);

    // A futex in shared memory wakes a waiter in another process.
    int *word = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0); *word = 0; c = fork();
    if (c == 0) { struct timespec t = {5, 0}; while (*word == 0) if (syscall(SYS_futex, word, 0 /* wait */, 0, &t, 0, 0) == -1 && errno == ETIMEDOUT) _exit(1); _exit(0); }
    usleep(100000); *word = 1; syscall(SYS_futex, word, 1 /* wake */, 1, 0, 0, 0);
    check("a futex in shared memory wakes another process", waitpid(c, &st, 0) == c && WIFEXITED(st) && WEXITSTATUS(st) == 0);

    // waitid can look at a finished child without collecting it.
    c = fork(); if (c == 0) _exit(9);
    siginfo_t si = {0}; int look = waitid(P_PID, c, &si, WEXITED | WNOWAIT);
    check("waitid looks without collecting", look == 0 && si.si_pid == c && si.si_code == CLD_EXITED && si.si_status == 9 && waitpid(c, &st, 0) == c && WEXITSTATUS(st) == 9);

    // alarm and a repeating timer.
    sa.sa_handler = on_chld; sigaction(SIGALRM, &sa, 0); chld = 0; alarm(1);
    int early = alarm(1); pause();
    struct itimerval tick = {{0, 20000}, {0, 20000}}, off = {{0, 0}, {0, 0}}; setitimer(ITIMER_REAL, &tick, &tick);   // new and old in the same place
    while (chld < 4) pause();
    setitimer(ITIMER_REAL, &off, 0);
    check("alarm and a repeating timer", early == 1 && chld >= 4);

    // Sessions and groups have rules.
    c = fork();
    if (c == 0) { int first = setsid() == getpid(), again = setsid() == -1 && errno == EPERM; _exit(first && again ? 0 : 1); }
    waitpid(c, &st, 0); int rules = WEXITSTATUS(st) == 0;
    c = fork(); if (c == 0) _exit(setpgid(0, 54321) == -1 && errno == EPERM ? 0 : 1);
    waitpid(c, &st, 0); check("session and group rules", rules && WEXITSTATUS(st) == 0);

    // mremap: memory that grows by moving keeps what was in it; the new part is zeros; shrinking stays put.
    unsigned char *mm = mmap(0, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); for (int i = 0; i < 8192; i++) mm[i] = (unsigned char)(i * 3);
    unsigned char *m2 = mremap(mm, 8192, 64 * 4096, MREMAP_MAYMOVE); int kept = m2 != MAP_FAILED;
    for (int i = 0; kept && i < 8192; i++) if (m2[i] != (unsigned char)(i * 3)) kept = 0;
    for (int i = 8192; kept && i < 64 * 4096; i += 997) if (m2[i] != 0) kept = 0;
    check("mremap grows, keeps and shrinks", kept && mremap(m2, 64 * 4096, 4096, 0) == m2 && m2[100] == (unsigned char)300);

    // The limit on open files is a real one: lowered, it stops open() and dup2(); the ceiling cannot be raised past what there is.
    struct rlimit lim, low, ask; getrlimit(RLIMIT_NOFILE, &lim); low = lim; low.rlim_cur = 40;
    int lowered = setrlimit(RLIMIT_NOFILE, &low) == 0, top = -1, held[64], ng = 0;
    while (ng < 64 && (held[ng] = open("/dev/null", O_RDONLY)) >= 0) { top = held[ng]; ng++; }
    int full = errno == EMFILE, far = dup2(0, 50) == -1 && errno == EBADF;
    for (int i = 0; i < ng; i++) close(held[i]);
    getrlimit(RLIMIT_NOFILE, &ask); int seen = ask.rlim_cur == 40 && ask.rlim_max == lim.rlim_max;
    ask.rlim_cur = 50; ask.rlim_max = 40; int upside = setrlimit(RLIMIT_NOFILE, &ask) == -1 && errno == EINVAL;
    ask.rlim_cur = 40; ask.rlim_max = 2000000; int beyond = setrlimit(RLIMIT_NOFILE, &ask) == -1 && errno == EPERM;
    setrlimit(RLIMIT_NOFILE, &lim);
    check("the open-file limit is kept and enforced", lowered && full && top == 39 && far && seen && upside && beyond);

    // A socket pair whose one end was shut for writing and is still open when the other end goes: closing it later is an
    // ordinary close. (node does this with a child's input; it used to trap the kernel.)
    int spr[2]; socketpair(AF_UNIX, SOCK_STREAM, 0, spr); shutdown(spr[0], SHUT_WR);
    long at_end = read(spr[1], buf, 1); close(spr[1]); int late = close(spr[0]);
    int sq[2]; socketpair(AF_UNIX, SOCK_STREAM, 0, sq);
    check("a shut end outlives its other end", at_end == 0 && late == 0 && sq[0] >= 0 && write(sq[0], "x", 1) == 1 && read(sq[1], buf, 1) == 1); close(sq[0]); close(sq[1]);

    // Many short-lived children, to catch leaks: 300 by vfork and exec.
    int okc = 0;
    for (int i = 0; i < 300; i++) {
        c = vfork(); if (c == 0) { execl("/proc/self/exe", argv[0], "nothing-to-do", (char *)0); _exit(1); }
        if (c > 0 && waitpid(c, &st, 0) == c && WIFEXITED(st) && WEXITSTATUS(st) == 0) okc++;
    }
    check("300 vfork children", okc == 300);

    // Scheduling: the ordinary kind, for everyone; the real-time kind is refused or not asked for.
    { int how = -1; struct sched_param sp = {9}; int r = pthread_getschedparam(pthread_self(), &how, &sp);
      check("how this thread is scheduled", r == 0 && how == SCHED_OTHER && sp.sched_priority == 0 && sched_get_priority_max(SCHED_FIFO) == 99 && sched_getscheduler(999999) == -1 && errno == ESRCH); }
    printf("procs: %d/%d passed\n", total - bad, total);
    return bad != 0;
}
