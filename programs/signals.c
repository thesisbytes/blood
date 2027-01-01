// Signals: handlers with full context, pausing another thread the way a garbage collector does (while it
// computes, and while it sleeps in each kind of system call), masks, alternate stacks, and catching a fault.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <setjmp.h>
#include <time.h>
#include <pthread.h>
#include <semaphore.h>
#include <ucontext.h>
#include <sys/epoll.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <poll.h>
#include <sys/eventfd.h>

static int fail(const char *what) { printf("signals: FAILED at %s (errno %d)\n", what, errno); return 1; }
static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }

static volatile int got; static volatile unsigned long handler_sp, handler_local;
static void note(int sig, siginfo_t *info, void *uc) {
    volatile double churn = 1.5; for (int i = 0; i < 50; i++) churn *= 1.0001;   // dirty the FP registers
    got = sig; handler_sp = ((ucontext_t *)uc)->uc_mcontext.gregs[REG_RSP]; handler_local = (unsigned long)&churn;
    if (info->si_signo != sig) got = -1;
}

// A collector pauses a thread by signalling it; the handler reports in, then sleeps until signalled again.
static sem_t parked; static volatile unsigned long paused_sp; static volatile int resumed;
static __thread int pausing;
static void pause_here(int sig, siginfo_t *info, void *uc) {
    (void)sig; (void)info;
    if (pausing) return;                      // the second signal, arriving inside sigsuspend: just wake up
    pausing = 1; paused_sp = ((ucontext_t *)uc)->uc_mcontext.gregs[REG_RSP];
    sem_post(&parked);
    sigset_t all; sigfillset(&all); sigdelset(&all, SIGUSR2); sigsuspend(&all);
    resumed++; pausing = 0;
}

static volatile unsigned long stack_lo, stack_hi; static volatile int in_place, eintrs, stop, wrong;
static sem_t gate; static int quiet_epoll, bell, tube[2];
static double sum_to(long n) { double s = 0; for (long i = 1; i <= n; i++) s += 1.0 / (double)i; return s; }
static void *worker(void *how) {
    char here; stack_hi = (unsigned long)&here; stack_lo = stack_hi - (512 << 10); in_place = 1;
    switch ((long)how) {
    case 0: { double want = sum_to(300000); while (!stop) if (sum_to(300000) != want) wrong++; } break;   // computing
    case 1: if (sem_wait(&gate)) eintrs = -1; break;                            // asleep on a futex
    case 2: { struct epoll_event e; int r; while ((r = epoll_wait(quiet_epoll, &e, 1, -1)) == -1 && errno == EINTR) eintrs++; if (r != 1) eintrs = -1; } break;
    case 3: { struct timespec t = {5, 0}; if (nanosleep(&t, 0) == -1 && errno == EINTR) eintrs++; } break;
    case 4: { char c; if (read(tube[0], &c, 1) != 1 || c != 'k') eintrs = -1; } break;   // restarted, not EINTR
    }
    return 0;
}

static sigjmp_buf back;
static void bounce(int sig) { siglongjmp(back, sig); }

int main(void) {
    struct sigaction sa = {0}; sa.sa_sigaction = note; sa.sa_flags = SA_SIGINFO; sigemptyset(&sa.sa_mask);
    if (sigaction(SIGUSR1, &sa, 0)) return fail("sigaction");
    char mark; raise(SIGUSR1);
    if (got != SIGUSR1) return fail("handler ran with the right signal");
    if (handler_sp < (unsigned long)&mark - 4096 || handler_sp > (unsigned long)&mark + 4096) return fail("context holds the interrupted stack pointer");

    sigset_t one, old; sigemptyset(&one); sigaddset(&one, SIGUSR1); got = 0;
    sigprocmask(SIG_BLOCK, &one, &old); raise(SIGUSR1);
    if (got) return fail("a blocked signal waits");
    sigset_t waiting; sigpending(&waiting); if (!sigismember(&waiting, SIGUSR1)) return fail("sigpending");
    sigprocmask(SIG_SETMASK, &old, 0);
    if (got != SIGUSR1) return fail("unblocking delivers it");

    stack_t alt = {malloc(65536), 0, 65536}; if (sigaltstack(&alt, 0)) return fail("sigaltstack");
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigaction(SIGUSR1, &sa, 0); raise(SIGUSR1);
    if (handler_local < (unsigned long)alt.ss_sp || handler_local > (unsigned long)alt.ss_sp + 65536) return fail("handler ran on the alternate stack");
    sa.sa_flags = SA_SIGINFO; sigaction(SIGUSR1, &sa, 0);

    // Pause and resume a thread in each state. Its registers must be readable, and it must carry on correctly.
    struct sigaction ps = {0}; ps.sa_sigaction = pause_here; ps.sa_flags = SA_SIGINFO | SA_RESTART; sigemptyset(&ps.sa_mask);
    sigaction(SIGUSR2, &ps, 0); sem_init(&parked, 0, 0); sem_init(&gate, 0, 0);
    quiet_epoll = epoll_create1(0); bell = eventfd(0, 0); struct epoll_event ev = {EPOLLIN, {0}}; epoll_ctl(quiet_epoll, EPOLL_CTL_ADD, bell, &ev);
    if (pipe(tube)) return fail("pipe");
    static const char *names[] = {"computing", "futex", "epoll", "nanosleep", "read"};
    for (long how = 0; how < 5; how++) {
        pthread_t th; in_place = 0; eintrs = 0; resumed = 0; long t0 = ms();
        pthread_create(&th, 0, worker, (void *)how);
        while (!in_place) usleep(1000);
        usleep(30000);
        int rounds = how == 0 ? 200 : how == 3 ? 1 : 3;     // nanosleep ends at its first signal
        for (int round = 0; round < rounds; round++) {
            pthread_kill(th, SIGUSR2);
            struct timespec limit; clock_gettime(CLOCK_REALTIME, &limit); limit.tv_sec += 5;
            if (sem_timedwait(&parked, &limit)) { printf("signals: %s thread never answered\n", names[how]); return fail("pause"); }
            if (paused_sp < stack_lo || paused_sp > stack_hi) { printf("signals: %s: stack pointer %lx outside %lx-%lx\n", names[how], paused_sp, stack_lo, stack_hi); return fail("paused registers"); }
            pthread_kill(th, SIGUSR2);
            for (int i = 0; resumed != round + 1 && i < 5000; i++) usleep(1000);
            if (resumed != round + 1) { printf("signals: %s thread never resumed\n", names[how]); return fail("resume"); }
            if (!how) usleep(200);
        }
        unsigned long tick = 1; char k = 'k';
        if (how == 0) stop = 1;
        if (how == 1) sem_post(&gate);
        if (how == 2 && write(bell, &tick, 8) != 8) return fail("write");
        if (how == 4 && write(tube[1], &k, 1) != 1) return fail("write");
        pthread_join(th, 0);
        if (how == 0 && wrong) { printf("signals: %d sums came out wrong\n", wrong); return fail("FP state survives 200 pauses"); }
        if (eintrs < 0) { printf("signals: %s\n", names[how]); return fail("system call after the pause"); }
        if (how == 2 && eintrs < 1) return fail("epoll_wait reports EINTR");
        if (how == 3 && (eintrs != 1 || ms() - t0 > 3000)) return fail("nanosleep ends early with EINTR");
    }

    signal(SIGSEGV, bounce);
    if (!sigsetjmp(back, 1)) { *(volatile int *)8 = 1; return fail("fault not raised"); }
    signal(SIGSEGV, SIG_DFL);

    signal(SIGUSR1, SIG_IGN); raise(SIGUSR1);
    if (kill(getpid(), 0) || pthread_kill(pthread_self(), 0)) return fail("signal 0 checks existence");
    if (sigaction(SIGKILL, &sa, 0) != -1) return fail("SIGKILL cannot be caught");
    // A signal blocked everywhere but inside the wait ends the wait, whether it came before or during it.
    sigset_t block, was, open_, now; sigemptyset(&open_); sigemptyset(&block); sigaddset(&block, SIGUSR2);
    struct sigaction na = { 0 }; na.sa_sigaction = note; na.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGUSR2, &na, 0); sigprocmask(SIG_BLOCK, &block, &was);
    int ep2 = epoll_create1(0), ready = eventfd(1, 0); struct epoll_event out; struct timespec five = { 5, 0 };
    for (int k = 0; k < 6; k++) {
        got = 0; long t0 = ms(); pid_t kid = 0;
        if (k < 3) raise(SIGUSR2); else if (!(kid = fork())) { usleep(200000); kill(getppid(), SIGUSR2); _exit(0); }
        if (got) return fail("the block");
        int r = k % 3 == 0 ? ppoll(0, 0, &five, &open_) : k % 3 == 1 ? pselect(0, 0, 0, 0, &five, &open_) : epoll_pwait(ep2, &out, 1, 5000, &open_);
        if (r != -1 || errno != EINTR || got != SIGUSR2 || ms() - t0 > 3000) return fail("a wait with its own mask");
        sigprocmask(0, 0, &now); if (!sigismember(&now, SIGUSR2)) return fail("the mask after such a wait");
        if (kid) waitpid(kid, 0, 0);
    }
    got = 0; struct pollfd pf = { ready, POLLIN, 0 }; sigset_t shut; sigfillset(&shut);
    if (ppoll(&pf, 1, &five, &shut) != 1) return fail("ppoll with something ready");
    sigprocmask(0, 0, &now); if (sigismember(&now, SIGTERM)) return fail("the mask after a wait that was ready");
    sigprocmask(SIG_SETMASK, &was, 0);
    puts("signals: all good"); return 0;
}
