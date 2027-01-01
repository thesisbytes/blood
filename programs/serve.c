// Incoming connections. Passes on Linux and on BloodOS.
//   serve PORT [ADDRESS]   listens (default on every address), answers each line in capitals; "quit" ends it
//   serve udp PORT         a UDP socket on 127.0.0.1 must not hear what comes from outside
//   serve self             checks listening, accepting and refusing over 127.0.0.1, inside one machine
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <ctype.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static int total, bad;
static void check(const char *what, int ok) { total++; if (!ok) { bad++; printf("serve: FAILED: %s (errno %d)\n", what, errno); } }

static struct sockaddr_in at(const char *ip, int port) {
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = inet_addr(ip); return a;
}
static int listener(const char *ip, int port, int backlog) {
    int s = socket(AF_INET, SOCK_STREAM, 0), one = 1; struct sockaddr_in a = at(ip, port);
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0 || listen(s, backlog) != 0) { close(s); return -1; }
    return s;
}
static int dial(const char *ip, int port) {
    int s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = at(ip, port);
    if (connect(s, (struct sockaddr *)&a, sizeof a) != 0) { int e = errno; close(s); errno = e; return -1; }
    return s;
}
static long read_all(int fd, char *b, long want) { long n = 0; while (n < want) { long r = read(fd, b + n, want - n); if (r <= 0) break; n += r; } return n; }

static int self(void) {
    signal(SIGPIPE, SIG_IGN);
    int st; char b[64];
    int ls = listener("127.0.0.1", 7100, 8);
    check("listen on 127.0.0.1", ls >= 0);
    struct pollfd pl = {ls, POLLIN, 0};
    fcntl(ls, F_SETFL, O_NONBLOCK);
    check("nobody waiting: poll says so, and a non-blocking accept says EAGAIN", poll(&pl, 1, 0) == 0 && accept(ls, 0, 0) == -1 && errno == EAGAIN);
    fcntl(ls, F_SETFL, 0);
    int two = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = at("127.0.0.1", 7100);
    check("a port is bound once", bind(two, (struct sockaddr *)&a, sizeof a) == -1 && errno == EADDRINUSE); close(two);
    check("nobody on the next port: refused", dial("127.0.0.1", 7101) == -1 && errno == ECONNREFUSED);
    // A socket calling its own port: Linux connects it to itself, BloodOS refuses. Either way it answers at once.
    int own = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in oa = at("127.0.0.1", 7105); int one = 1; setsockopt(own, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    alarm(5); int ob = bind(own, (struct sockaddr *)&oa, sizeof oa), oc = connect(own, (struct sockaddr *)&oa, sizeof oa); alarm(0);
    check("a socket calling its own port gets an answer", ob == 0 && (oc == 0 || errno == ECONNREFUSED)); close(own);

    pid_t c = fork();
    if (c == 0) { int s = dial("127.0.0.1", 7100); if (s < 0) _exit(1); write(s, "ping", 4); int ok = read_all(s, b, 4) == 4 && !memcmp(b, "PING", 4); _exit(ok ? 0 : 2); }
    struct sockaddr_in who = {0}, me = {0}; socklen_t wl = sizeof who, ml = sizeof me;
    int s = poll(&pl, 1, 5000) == 1 ? accept(ls, (struct sockaddr *)&who, &wl) : -1;
    check("accept, with the caller's address", s >= 0 && who.sin_family == AF_INET && who.sin_addr.s_addr == inet_addr("127.0.0.1") && who.sin_port != 0);
    check("the accepted end knows its own port", getsockname(s, (struct sockaddr *)&me, &ml) == 0 && ntohs(me.sin_port) == 7100);
    long r = read_all(s, b, 4); write(s, "PING", 4);
    check("bytes both ways", r == 4 && !memcmp(b, "ping", 4) && waitpid(c, &st, 0) == c && WEXITSTATUS(st) == 0);
    check("the caller closed: end of file", read(s, b, 4) == 0); close(s);

    // Three callers before anyone accepts: all three are there afterwards.
    int d[3]; for (int i = 0; i < 3; i++) d[i] = dial("127.0.0.1", 7100);
    int got = 0; for (int i = 0; i < 3; i++) { int x = poll(&pl, 1, 2000) == 1 ? accept(ls, 0, 0) : -1; if (x >= 0) { got++; close(x); } }
    check("connections made before accept wait for it", d[0] >= 0 && d[1] >= 0 && d[2] >= 0 && got == 3);
    for (int i = 0; i < 3; i++) { check("the server closed first: end of file", read(d[i], b, 4) == 0); close(d[i]); }

    // 300 KB from a child, every byte checked.
    c = fork();
    if (c == 0) { int k = dial("127.0.0.1", 7100); static char out[300000]; for (int i = 0; i < 300000; i++) out[i] = (char)(i * 13 + i / 251); long o = 0; while (o < 300000) { long w = write(k, out + o, 300000 - o); if (w <= 0) _exit(1); o += w; } close(k); _exit(0); }
    s = accept(ls, 0, 0); static char in[300000]; long n = read_all(s, in, 300000); int same = n == 300000;
    for (int i = 0; same && i < 300000; i++) if (in[i] != (char)(i * 13 + i / 251)) same = 0;
    check("300 KB through a connection, in order", same && read(s, b, 1) == 0 && waitpid(c, &st, 0) == c && WEXITSTATUS(st) == 0); close(s);

    // A listener that goes away with a caller still waiting: the caller is cut off, not left hanging.
    int w = dial("127.0.0.1", 7100); close(ls);
    struct pollfd pw = {w, POLLIN, 0}; int woke = poll(&pw, 1, 5000); long e = read(w, b, 4);
    check("the listener closed with a caller waiting: the caller hears it", w >= 0 && woke == 1 && (e == 0 || (e == -1 && errno == ECONNRESET))); close(w);
    check("and the port refuses again", dial("127.0.0.1", 7100) == -1 && errno == ECONNREFUSED);
    ls = listener("127.0.0.1", 7100, 8); check("and can be listened on again", ls >= 0);

    // A listener is not a connection, and shutdown stops it.
    struct sockaddr_in self_at = at("127.0.0.1", 7100); int yes = 0; socklen_t yl = sizeof yes; char ops[40]; socklen_t ol = sizeof ops;
    check("no sending, receiving or connecting on a listener", send(ls, "x", 1, MSG_NOSIGNAL) == -1 && errno == EPIPE && recv(ls, b, 1, MSG_DONTWAIT) == -1 && errno == ENOTCONN && connect(ls, (struct sockaddr *)&self_at, sizeof self_at) == -1 && errno == EISCONN);
    check("it says it listens, and has no IP options", getsockopt(ls, SOL_SOCKET, SO_ACCEPTCONN, &yes, &yl) == 0 && yes == 1 && getsockopt(ls, IPPROTO_IP, IP_OPTIONS, ops, &ol) == 0 && ol == 0);
    check("shutdown stops it", shutdown(ls, SHUT_RDWR) == 0 && dial("127.0.0.1", 7100) == -1 && errno == ECONNREFUSED && accept(ls, 0, 0) == -1 && errno == EINVAL); close(ls);

    printf("serve: %d/%d passed\n", total - bad, total);
    return bad != 0;
}

// Two UDP sockets, PORT on 127.0.0.1 and PORT+1 on every address. Something is sent to both from outside.
static int udp(int port) {
    struct pollfd p[2]; char b[64];
    for (int i = 0; i < 2; i++) { p[i].fd = socket(AF_INET, SOCK_DGRAM, 0); p[i].events = POLLIN; struct sockaddr_in a = at(i ? "0.0.0.0" : "127.0.0.1", port + i); if (bind(p[i].fd, (struct sockaddr *)&a, sizeof a)) { perror("bind"); return 1; } }
    printf("udp: waiting\n");
    int open = poll(p + 1, 1, 10000) == 1 && recv(p[1].fd, b, sizeof b, 0) > 0; usleep(200000);
    int inside = poll(p, 1, 0) == 1;
    printf("udp: the open one heard %s, the inside one %s\n", open ? "it" : "nothing", inside ? "TOO" : "nothing"); return !open || inside;
}

int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    if (argc > 2 && !strcmp(argv[1], "udp")) return udp(atoi(argv[2]));
    if (argc > 1 && !strcmp(argv[1], "self")) return self();
    if (argc > 1 && !strcmp(argv[1], "nocard")) {   // only for a machine without a network card: nothing outside can be reached, and it says so
        int o = dial("10.0.2.2", 80), e1 = errno; struct sockaddr_in to = at("10.0.2.2", 9); int u = socket(AF_INET, SOCK_DGRAM, 0);
        long sent = sendto(u, "x", 1, 0, (struct sockaddr *)&to, sizeof to); int e2 = errno;
        printf("serve: no card: connect %s, datagram %s\n", o == -1 && e1 == ENETUNREACH ? "unreachable" : "WRONG", u >= 0 && (sent == 1 || e2 == ENETUNREACH) ? "harmless" : "WRONG"); return 0;
    }
    if (argc < 2) { puts("usage: serve PORT [ADDRESS] | serve self"); return 2; }
    int ls = listener(argc > 2 ? argv[2] : "0.0.0.0", atoi(argv[1]), 8);
    if (ls < 0) { printf("serve: cannot listen (errno %d)\n", errno); return 1; }
    printf("serve: listening on %s\n", argv[1]);
    for (;;) {
        int s = accept(ls, 0, 0); if (s < 0) continue;
        char b[256]; long n = 0;
        while (n < 255) { long r = read(s, b + n, 1); if (r <= 0 || b[n] == '\n') break; n++; }
        b[n] = 0;
        if (!strcmp(b, "quit")) { write(s, "bye\n", 4); close(s); puts("serve: told to quit"); return 0; }
        for (long i = 0; i < n; i++) b[i] = toupper((unsigned char)b[i]);
        b[n] = '\n'; write(s, b, n + 1); close(s);
    }
}
