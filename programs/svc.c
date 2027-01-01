// For the tests of programs that start by themselves (docs/services.md).
//   svc stay          prints a line each second, for ever
//   svc quit          prints a line and ends with status 3
//   svc port N        as whoever it is: listens on port N, says who it is and what it may not do, then stays
//   svc wait SECS     a program to run in front while services do their thing
//   svc flood         prints three megabytes at once, then nothing
//   svc deaf          does not hear SIGTERM
//   svc left          leaves a deaf child on port 8088 and ends: the next one wants that port too
//   svc big           one write of fifty megabytes
//   svc logs NAME     says whether NAME's log stayed short and the one before it was kept
//   svc burn N        N processes that compute for ever. The first counts the alarms it hears, ten a second, and when
//                     asked to end does a second of computing first and says how that went
//   svc share NAME S LOW HIGH   whether service NAME had between LOW and HIGH percent of the processor over S seconds,
//                     going by what `services` says
//   svc again NAME    deaf to being told to end: computes, and asks for its own restart (it is service NAME) over and over
//   svc leave         leaves two deaf children computing and ends after eleven seconds, over and over
//   svc total NAME S LOW HIGH   as share, but over all runs of the service in those S seconds
//   svc clock         whether a process's own clock counts the system calls made for it
//   svc work MOST     three seconds of computing, and whether they took under MOST seconds
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <netinet/in.h>
static void on_term(int s) { (void)s; write(1, "svc: asked to end\n", 18); _exit(0); }
static int listen_on(int port) { int s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) }; int one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 4)) { int e = errno; close(s); errno = e; return -1; } return s; }
static volatile int alarms, ending;
static void on_alarm(int s) { (void)s; alarms++; }
static void on_end(int s) { (void)s; ending = 1; }
static double clock_of(int id) { struct timespec t; clock_gettime(id, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static volatile unsigned long sink;
static void compute(long n) { unsigned long x = 88172645463325252ul; for (long i = 0; i < n; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; } sink += x; }
// What `services` says service `name` has had of the processor, in seconds; -1 if it does not say.
static double used_by(const char *name) {
    char said[8000], key[64]; int f = open("/proc/services", O_RDONLY); if (f < 0) return -1; long n = read(f, said, sizeof said - 1); close(f); if (n < 0) return -1; said[n] = 0;
    snprintf(key, sizeof key, "  %s: ", name); char *line = strstr(said, key); if (!line) return -1; char *end = strchr(line, '\n'); if (end) *end = 0;
    char *at = strstr(line, "processor "); return at ? atof(at + 10) : -1;
}
int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0); signal(SIGTERM, on_term);
    const char *mode = argc > 1 ? argv[1] : "";
    if (!strcmp(mode, "burn")) {
        int n = argc > 2 ? atoi(argv[2]) : 1; pid_t kids[8]; if (n > 8) n = 8;
        for (int i = 1; i < n; i++) { kids[i] = fork(); if (kids[i] == 0) { signal(SIGTERM, SIG_DFL); for (;;) compute(1000000); } }
        signal(SIGTERM, on_end); signal(SIGALRM, on_alarm);
        struct itimerval every = { { 0, 100000 }, { 0, 100000 } }; setitimer(ITIMER_REAL, &every, 0);
        double began = clock_of(CLOCK_MONOTONIC); printf("svc: %d burning\n", n);
        while (!ending) compute(20000);
        double asked = clock_of(CLOCK_MONOTONIC), own = clock_of(CLOCK_PROCESS_CPUTIME_ID);
        int heard = alarms; every.it_value.tv_usec = every.it_interval.tv_usec = 0; setitimer(ITIMER_REAL, &every, 0);
        while (clock_of(CLOCK_PROCESS_CPUTIME_ID) < own + 1.0) compute(20000);       // its last work: one second of the processor
        double took = clock_of(CLOCK_MONOTONIC) - asked, ran = asked - began;
        printf("svc: burner ended after its last work, which took %s; alarms heard: %s (%d in %.0f s)\n", took < 2.5 ? "no longer than it should" : "TOO LONG", ran > 0 && heard >= ran * 7 ? "as they came" : "TOO FEW", heard, ran);
        return 0;
    }
    if (!strcmp(mode, "share") && argc > 5) {   // svc share NAME SECS LOW HIGH
        double a = used_by(argv[2]), t0 = clock_of(CLOCK_MONOTONIC); sleep(atoi(argv[3])); double b = used_by(argv[2]), t1 = clock_of(CLOCK_MONOTONIC);
        if (a < 0 || b < 0 || t1 <= t0) { printf("svc: services says nothing of %s's processor time\n", argv[2]); return 1; }
        double had = (b - a) * 100 / (t1 - t0); int fine = had >= atof(argv[4]) && had <= atof(argv[5]);
        printf("svc: %s had %s %s%% and %s%% of the processor (%.1f%% over %.1f s)\n", argv[2], fine ? "between" : "NOT between", argv[4], argv[5], had, t1 - t0); return !fine;
    }
    if (!strcmp(mode, "again") && argc > 2) {
        signal(SIGTERM, SIG_IGN); double t0 = clock_of(CLOCK_MONOTONIC); while (clock_of(CLOCK_MONOTONIC) < t0 + .3) compute(20000);
        char line[80]; snprintf(line, sizeof line, "%s restart\n", argv[2]); int f = open("/proc/services", O_RDWR); if (f < 0 || write(f, line, strlen(line)) < 0) printf("svc: cannot ask\n"); for (;;) compute(1000000);
    }
    if (!strcmp(mode, "leave")) {
        for (int i = 0; i < 2; i++) if (fork() == 0) { signal(SIGTERM, SIG_IGN); for (;;) compute(1000000); }
        sleep(11); return 0;
    }
    if (!strcmp(mode, "total") && argc > 5) {
        double had = 0, last = used_by(argv[2]), t0 = clock_of(CLOCK_MONOTONIC), t = t0; if (last < 0) last = 0;
        while ((t = clock_of(CLOCK_MONOTONIC)) < t0 + atoi(argv[3])) { usleep(100000); double b = used_by(argv[2]); if (b < 0) continue; had += b >= last ? b - last : b; last = b; }
        had = had * 100 / (t - t0); int fine = had >= atof(argv[4]) && had <= atof(argv[5]);
        printf("svc: %s had %s %s%% and %s%% of the processor in all its runs (%.1f%% over %.1f s)\n", argv[2], fine ? "between" : "NOT between", argv[4], argv[5], had, t - t0); return !fine;
    }
    if (!strcmp(mode, "clock")) {
        static char mb[8 << 20]; double own = clock_of(CLOCK_PROCESS_CPUTIME_ID), t0 = clock_of(CLOCK_MONOTONIC);
        while (clock_of(CLOCK_MONOTONIC) < t0 + 1) { int f = open("/tmp/clock", O_CREAT | O_WRONLY | O_TRUNC, 0644); write(f, mb, sizeof mb); close(f); } unlink("/tmp/clock");
        own = clock_of(CLOCK_PROCESS_CPUTIME_ID) - own; printf("svc: a second of writing counts %s (%.2f)\n", own > .2 && own < 1.2 ? "as processor time" : "WRONG", own); return 0;
    }
    if (!strcmp(mode, "work") && argc > 2) {    // svc work MOST
        // Sized by the program's own processor time, so that it is the same piece of work on a fast machine and a slow one.
        double own = clock_of(CLOCK_PROCESS_CPUTIME_ID), t0 = clock_of(CLOCK_MONOTONIC);
        while (clock_of(CLOCK_PROCESS_CPUTIME_ID) < own + 3.0) compute(20000);
        double took = clock_of(CLOCK_MONOTONIC) - t0;
        printf("svc: three seconds of computing took %s %s s (%.1f)\n", took < atof(argv[2]) ? "under" : "MORE THAN", argv[2], took); return 0;
    }
    if (!strcmp(mode, "ask") || !strcmp(mode, "stopself")) {   // asks the kernel as `service` does, through /proc/services
        char line[300], said[4000]; snprintf(line, sizeof line, "%s %s\n", !strcmp(mode, "stopself") ? "self" : argc > 2 ? argv[2] : "", !strcmp(mode, "stopself") ? "stop" : argc > 3 ? argv[3] : "");
        int f = open("/proc/services", argc > 2 || !strcmp(mode, "stopself") ? O_RDWR : O_RDONLY); if (f < 0) { printf("svc: cannot ask (errno %d)\n", errno); return 1; }
        if ((argc > 2 || !strcmp(mode, "stopself")) && write(f, line, strlen(line)) < 0) { printf("svc: asking failed (errno %d)\n", errno); return 1; }
        long n = read(f, said, sizeof said - 1); if (n > 0) write(1, said, n);
        if (!strcmp(mode, "stopself")) for (;;) sleep(1);
        return 0;
    }
    if (!strcmp(mode, "ask2")) {   // two at once
        for (int i = 0; i < 2; i++) if (fork() == 0) { int f = open("/proc/services", O_RDWR); char b[200]; _exit(f < 0 || write(f, "stay restart\n", 13) != 13 || read(f, b, sizeof b) <= 0); }
        int a, b; wait(&a); wait(&b); printf("svc: two asked, %s\n", a == 0 && b == 0 ? "both answered" : "ONE FAILED"); return 0;
    }
    if (!strcmp(mode, "attack")) {   // who may not ask, and what may not be asked
        static char big[100000]; memset(big, 'a', sizeof big); int f = open("/proc/services", O_RDWR);
        int longer = write(f, big, sizeof big) == -1 && errno == EINVAL, odd = write(f, "st\001ay stop\n", 12) == -1 && errno == EINVAL;
        int none = write(f, "nothere stop\n", 13) == 13; char said[200] = ""; read(f, said, sizeof said - 1);
        setgid(65534); setuid(65534);
        int dropped = write(f, "stay stop\n", 10) == -1 && errno == EACCES, shut = open("/proc/services", O_RDWR) == -1 && errno == EACCES, look = open("/proc/services", O_RDONLY) == -1 && errno == EACCES;
        printf("svc: a long line %s, odd bytes %s, a name that is none: %.15s, root given up %s, not root %s, not even the list %s\n", longer ? "refused" : "TAKEN", odd ? "refused" : "TAKEN",
               none ? said : "NOT ANSWERED", dropped ? "refused" : "TAKEN", shut ? "refused" : "TAKEN", look ? "refused" : "SHOWN"); return 0;
    }
    if (!strcmp(mode, "eat")) {   // takes memory a megabyte at a time and uses it, until it is told no; then says how much it got, and stays
        int got = 0; for (; got < 400; got++) { char *b = malloc(1 << 20); if (!b) break; memset(b, 'e', 1 << 20); }
        printf("svc: ate %d MB, then %s\n", got, got < 400 ? "was told no" : "NOBODY STOPPED IT"); for (;;) sleep(60);
    }
    if (!strcmp(mode, "limits")) {   // under `memory 20M`: copies of itself and shared memory count, memory given back does not, and a file only read is free
        char *b = mmap(0, 12 << 20, 3, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (b == MAP_FAILED) { puts("svc: no memory at all"); for (;;) sleep(60); }
        memset(b, 'l', 12 << 20);
        // fork copies nothing now (docs/fork.md): a helper that only looks is free, one that writes all of it is stopped at the limit.
        int kid = fork(); if (kid == 0) _exit(b[5 << 20] == 'l' ? 0 : 1); int st = -1; if (kid > 0) wait(&st); int helper = kid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
        kid = fork(); if (kid == 0) { memset(b, 'k', 12 << 20); _exit(0); } st = 0; if (kid > 0) wait(&st); int writer = kid > 0 && WIFSIGNALED(st) && b[5 << 20] == 'l';
        munmap(b, 12 << 20); int back = 0, shared = 0;
        for (int i = 0; i < 10; i++) { b = mmap(0, 12 << 20, 3, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (b == MAP_FAILED) continue; memset(b, 'l', 12 << 20); munmap(b, 12 << 20); back++; }
        for (; shared < 20; shared++) { b = mmap(0, 4 << 20, 3, MAP_SHARED | MAP_ANONYMOUS, -1, 0); if (b == MAP_FAILED) break; memset(b, 'l', 4 << 20); }
        int f = open("/bin/svc", O_RDONLY); int file = mmap(0, 30 << 20, PROT_READ, MAP_PRIVATE, f, 0) != MAP_FAILED;
        printf("svc: a helper %s, a copy that writes %s, given back and taken again %d of 10, shared %s, a file to read %s\n", helper ? "started" : "REFUSED", writer ? "stopped" : "NOT STOPPED", back, shared < 5 ? "stopped" : "NOT STOPPED", file ? "allowed" : "REFUSED"); for (;;) sleep(60);
    }
    if (!strcmp(mode, "late")) {   // reserves first and uses it later: the limit holds there too, and its log says why it ended
        char *b = mmap(0, 100 << 20, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); mprotect(b, 100 << 20, 3); memset(b, 'l', 100 << 20); puts("svc: NOBODY STOPPED IT"); return 0;
    }
    if (!strcmp(mode, "count") && argc > 3) {   // how many lines of NAME's log have WORD in them: "few" below 3, "many" from 3
        char a[128], line[2000]; snprintf(a, sizeof a, "/var/log/%s.log", argv[2]); FILE *f = fopen(a, "r"); int n = 0;
        while (f && fgets(line, sizeof line, f)) if (strstr(line, argv[3])) n++;
        printf("svc: %s in %s's log: %s\n", argv[3], argv[2], n >= 3 ? "many" : n > 0 ? "few" : "none"); return 0;
    }
    if (!strcmp(mode, "quit")) { printf("svc: quitting, pid %d\n", (int)getpid()); return 3; }
    if (!strcmp(mode, "wait")) { sleep(argc > 2 ? atoi(argv[2]) : 1); puts("svc: waited"); return 0; }
    if (!strcmp(mode, "port") && argc > 2) {
        int port = atoi(argv[2]), s = listen_on(port), other = listen_on(port + 1), e = errno, root = open("/root", O_RDONLY);
        char cwd[256] = ""; getcwd(cwd, sizeof cwd);
        printf("svc: uid %d, port %d %s, port %d %s, /root %s, in %s, stdin %s\n", (int)getuid(), port, s >= 0 ? "ok" : "refused", port + 1,
               other < 0 && e == EACCES ? "refused" : "OPEN", root < 0 ? "closed" : "OPEN", cwd, read(0, cwd, 1) == 0 ? "empty" : "NOT EMPTY");
    }
    if (!strcmp(mode, "flood")) {   // three megabytes as fast as it can, then quiet: a log must not grow with it
        static char line[1000]; memset(line, 'f', sizeof line - 1); line[sizeof line - 1] = '\n';
        for (int i = 0; i < 3000; i++) write(1, line, sizeof line);
        for (;;) sleep(60);
    }
    if (!strcmp(mode, "deaf")) { signal(SIGTERM, SIG_IGN); printf("svc: deaf, pid %d\n", (int)getpid()); for (;;) sleep(60); }
    if (!strcmp(mode, "left")) {
        int s = listen_on(8088); printf("svc: left %s\n", s >= 0 ? "has the port" : "PORT TAKEN");
        if (!fork()) { signal(SIGTERM, SIG_IGN); for (;;) sleep(60); }
        sleep(1); return 1;
    }
    if (!strcmp(mode, "big")) { long n = 50 << 20; char *b = malloc(n); memset(b, 'b', n); printf("svc: big %s\n", write(1, b, n) == n ? "all" : "SHORT");
        printf("svc: longer %s\n", ftruncate(1, 900 << 20) ? "refused" : "ALLOWED"); for (;;) sleep(60); }
    if (!strcmp(mode, "logs") && argc > 2) {   // how long a service's log and the one before it are
        char a[128], b[128]; snprintf(a, sizeof a, "/var/log/%s.log", argv[2]); snprintf(b, sizeof b, "/var/log/%s.log.1", argv[2]);
        int f = open(a, O_RDONLY), g = open(b, O_RDONLY); long n = f < 0 ? -1 : lseek(f, 0, SEEK_END), m = g < 0 ? -1 : lseek(g, 0, SEEK_END);
        printf("svc: log %s, the one before %s\n", n >= 0 && n <= 1048576 ? "short" : "LONG OR MISSING", m >= 1000000 && m <= 1048576 ? "kept" : "MISSING OR SMALL"); return 0;
    }
    if (!strcmp(mode, "stay") || !strcmp(mode, "port")) for (int n = 1;; n++) { printf("svc: up %d, pid %d\n", n, (int)getpid()); sleep(1); }
    puts("usage: svc stay | quit | port N | wait SECS"); return 2;
}
