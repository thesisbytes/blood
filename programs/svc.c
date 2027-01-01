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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <netinet/in.h>
static void on_term(int s) { (void)s; write(1, "svc: asked to end\n", 18); _exit(0); }
static int listen_on(int port) { int s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) }; int one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 4)) { int e = errno; close(s); errno = e; return -1; } return s; }
int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0); signal(SIGTERM, on_term);
    const char *mode = argc > 1 ? argv[1] : "";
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
