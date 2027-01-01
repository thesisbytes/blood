// Virtual terminals and named local sockets: what tmux stands on. Passes on Linux and on BloodOS.
#define _GNU_SOURCE
#include <sys/uio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <poll.h>
#include <termios.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>

static int total, bad;
static void check(const char *what, int ok) { total++; if (!ok) { bad++; printf("ptys: FAILED: %s (errno %d)\n", what, errno); } }
static volatile int winched;
static void on_winch(int s) { (void)s; winched = 1; }
static void on_int(int s) { (void)s; _exit(42); }

// Reads until `want` bytes came or a second passed.
static long get(int fd, char *b, long want) {
    long n = 0; struct pollfd p = {fd, POLLIN, 0};
    while (n < want && poll(&p, 1, 1000) > 0) { long r = read(fd, b + n, want - n); if (r <= 0) break; n += r; }
    b[n > 0 ? n : 0] = 0; return n;
}

// `ptys console`: the console itself, with someone typing "tmu" each time it says "type:".
static int console(void) {
    int good = 0, st; const char *n[] = {"now", "drain", "flush"}; int how[] = {TCSANOW, TCSADRAIN, TCSAFLUSH};
    for (int i = 0; i < 3; i++) {
        struct termios t, o; char b[64] = {0}; int k = 0, r; struct pollfd q = {0, POLLIN, 0};
        printf("type:%s\n", n[i]); fflush(stdout); usleep(1500000); tcgetattr(0, &t); o = t; t.c_lflag &= ~(ICANON | ECHO); tcsetattr(0, how[i], &t);
        while (k < 60 && poll(&q, 1, 300) > 0 && (r = read(0, b + k, 60 - k)) > 0) k += r;
        tcsetattr(0, TCSANOW, &o); int y = !strcmp(b, i == 2 ? "" : "tmu"); good += y; if (!y) printf("console: WRONG: %s left '%s'\n", n[i], b);
    }
    pid_t k = fork(); if (!k) { setsid(); int g = getpid(); _exit(ioctl(0, TIOCSPGRP, &g) == -1 && errno == ENOTTY ? 0 : 1); }
    waitpid(k, &st, 0); good += st == 0; if (st) printf("console: WRONG: another session took Ctrl-C\n");
    printf("console: %d of 4 right\n", good); return good != 4;
}
// The console without anyone typing: reads that do not wait (VMIN 0), reads that wait a little (VTIME),
// and a new size arriving as SIGWINCH.
static long ms_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static int timing(void) {
    int good = 0; struct termios t, o; char b[8]; tcgetattr(0, &t); o = t;
    good += t.c_cc[VMIN] == 1; if (!good) printf("timing: WRONG: the last program's VMIN is still there\n");
    t.c_lflag &= ~(ICANON | ECHO); t.c_cc[VMIN] = 0; t.c_cc[VTIME] = 0; tcsetattr(0, TCSANOW, &t);
    long a = ms_now(); int r = read(0, b, 8); long took = ms_now() - a;
    int y = r == 0 && took < 200; good += y; if (!y) printf("timing: WRONG: VMIN 0 read gave %d after %ld ms\n", r, took);
    t.c_cc[VTIME] = 3; tcsetattr(0, TCSANOW, &t);
    a = ms_now(); r = read(0, b, 8); took = ms_now() - a;
    y = r == 0 && took >= 250 && took < 2000; good += y; if (!y) printf("timing: WRONG: VTIME 3 read gave %d after %ld ms\n", r, took);
    struct termios back; tcgetattr(0, &back); y = back.c_cc[VMIN] == 0 && back.c_cc[VTIME] == 3;
    tcsetattr(0, TCSANOW, &o);
    struct winsize w, w2; ioctl(0, TIOCGWINSZ, &w); struct winsize n = w; n.ws_row = w.ws_row == 33 ? 34 : 33; n.ws_col = 99;
    signal(SIGWINCH, on_winch); winched = 0; ioctl(0, TIOCSWINSZ, &n); for (int i = 0; i < 100 && !winched; i++) usleep(10000);
    ioctl(0, TIOCGWINSZ, &w2); y = y && winched && w2.ws_row == n.ws_row && w2.ws_col == 99; good += y;
    if (!y) printf("timing: WRONG: settings read back or resize (winch %d, %dx%d)\n", winched, w2.ws_row, w2.ws_col);
    ioctl(0, TIOCSWINSZ, &w);
    printf("timing: %d of 4 right\n", good); return good != 4;
}
// Ends without putting the terminal back. The next program must not inherit that from the prompt.
static int careless(void) { struct termios t; tcgetattr(0, &t); t.c_lflag &= ~(ICANON | ECHO); t.c_cc[VMIN] = 0; tcsetattr(0, TCSANOW, &t); return 0; }
int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "careless")) return careless();
    if (argc > 1 && !strcmp(argv[1], "console")) return console();
    if (argc > 1 && !strcmp(argv[1], "timing")) return timing();
    if (argc > 1 && !strcmp(argv[1], "bigwrite")) {   // one write of 100,000 bytes to the terminal must put out all of them
        static char big[100000]; for (int i = 0; i < 100000; i++) big[i] = i % 64 == 63 ? '\n' : '.';
        long w, at = (long)big, n = sizeof big;   // and, as every system call, leave the buffer and length registers alone
        __asm__ volatile("syscall" : "=a"(w), "+S"(at), "+d"(n) : "0"(1L), "D"(1L) : "rcx", "r11", "memory");
        if (at != (long)big || n != sizeof big) { puts("\nbigwrite: registers moved"); return 1; }
        printf("\nbigwrite: wrote %ld of 100000\n", w); return w != 100000;
    }
    if (argc > 1 && !strcmp(argv[1], "bigwritev")) {   // the same in three pieces with writev: all of them, in one call
        static char big[100000]; for (int i = 0; i < 100000; i++) big[i] = i % 64 == 63 ? '\n' : '.';
        struct iovec v[3] = {{big, 7}, {big + 7, 60000}, {big + 60007, 39993}};
        // Refused before anything is printed: a bad address, a negative length (it used to print what lay behind), too many.
        struct iovec no[2] = {{(void *)8, 5}, {big, (size_t)-5}};
        if (writev(1, no, 1) != -1 || errno != EFAULT || writev(1, no + 1, 1) != -1 || errno != EINVAL || writev(1, v, 1025) != -1 || errno != EINVAL) { puts("bigwritev: a bad list got through"); return 1; }
        long w = writev(1, v, 3); printf("\nbigwritev: wrote %ld of 100000\n", w); return w != 100000;
    }
    setvbuf(stdout, 0, _IONBF, 0);
    char b[256]; int st;
    int m = posix_openpt(O_RDWR | O_NOCTTY);
    check("a new terminal", m >= 0 && grantpt(m) == 0 && unlockpt(m) == 0 && ptsname(m) != 0);
    char name[64]; snprintf(name, sizeof name, "%s", ptsname(m));
    int s = open(name, O_RDWR | O_NOCTTY);
    check("its other side opens and is a terminal", s >= 0 && isatty(s) && isatty(m) && !strncmp(name, "/dev/pts/", 9));
    char *tn = ttyname(s); check("ttyname agrees with ptsname", tn && !strcmp(tn, name));

    struct pollfd pm = {m, POLLIN, 0};
    check("nothing to read at first", poll(&pm, 1, 0) == 0);
    write(m, "abc\n", 4);
    check("a typed line arrives whole", get(s, b, 4) == 4 && !strcmp(b, "abc\n"));
    check("and is echoed with a carriage return", get(m, b, 5) == 5 && !strcmp(b, "abc\r\n"));
    write(m, "ab\x7f" "c\n", 5);
    check("backspace edits the line", get(s, b, 3) == 3 && !strcmp(b, "ac\n"));
    get(m, b, 200);
    write(s, "x\n", 2);
    check("output gets a carriage return", get(m, b, 3) == 3 && !strcmp(b, "x\r\n"));
    struct pollfd ps = {s, POLLIN, 0};
    write(m, "half", 4);
    check("half a line is not readable yet", poll(&ps, 1, 100) == 0);
    write(m, "\x15\x04", 2); get(m, b, 200);
    check("Ctrl-U wipes it, Ctrl-D on an empty line is end of file", poll(&ps, 1, 1000) == 1 && read(s, b, 10) == 0);

    struct winsize w = {37, 111, 0, 0}, w2 = {0};
    check("window size", ioctl(m, TIOCSWINSZ, &w) == 0 && ioctl(s, TIOCGWINSZ, &w2) == 0 && w2.ws_row == 37 && w2.ws_col == 111);

    struct termios t, raw; tcgetattr(s, &t); raw = t; cfmakeraw(&raw); tcsetattr(s, TCSANOW, &raw);
    write(m, "q", 1);
    check("raw mode: one key arrives at once, unechoed", get(s, b, 1) == 1 && b[0] == 'q' && poll(&pm, 1, 100) == 0);
    tcsetattr(s, TCSANOW, &t);

    // A child with the terminal as its own: /dev/tty is it, a resize says SIGWINCH, Ctrl-C says SIGINT.
    int ready[2]; pipe(ready);
    pid_t c = fork();
    if (c == 0) {
        close(m); setsid(); if (ioctl(s, TIOCSCTTY, 0) != 0) _exit(1);
        signal(SIGWINCH, on_winch); signal(SIGINT, on_int);
        int own = open("/dev/tty", O_RDWR); if (own < 0 || write(own, "T", 1) != 1) _exit(2);
        if (tcgetpgrp(s) != getpgrp()) _exit(3);
        write(ready[1], "r", 1);
        for (int i = 0; i < 300 && !winched; i++) usleep(10000);
        if (!winched) _exit(4);
        write(ready[1], "w", 1);
        for (int i = 0; i < 300; i++) usleep(10000);
        _exit(5);
    }
    close(ready[1]);
    check("the child takes the terminal, and /dev/tty is it", get(ready[0], b, 1) == 1 && get(m, b, 1) == 1 && b[0] == 'T');
    w.ws_row = 40; ioctl(m, TIOCSWINSZ, &w);
    check("a resize sends SIGWINCH", get(ready[0], b, 1) == 1 && b[0] == 'w');
    write(m, "\x03", 1);
    check("Ctrl-C sends SIGINT to the terminal's program", waitpid(c, &st, 0) == c && WIFEXITED(st) && WEXITSTATUS(st) == 42);
    get(m, b, 200);

    // Closing the terminal hangs up its session.
    c = fork();
    if (c == 0) { close(m); setsid(); ioctl(s, TIOCSCTTY, 0); write(s, "up", 2); for (int i = 0; i < 300; i++) usleep(10000); _exit(9); }
    get(m, b, 2); close(s);
    close(m);
    check("closing the terminal sends SIGHUP", waitpid(c, &st, 0) == c && WIFSIGNALED(st) && WTERMSIG(st) == SIGHUP);

    // With every program gone, the terminal's owner reads an error, not silence.
    m = posix_openpt(O_RDWR | O_NOCTTY); grantpt(m); unlockpt(m); s = open(ptsname(m), O_RDWR | O_NOCTTY);
    write(s, "bye", 3); close(s);
    long got = get(m, b, 3); errno = 0;
    check("after the last program leaves: the rest, then EIO", got == 3 && read(m, b, 10) == -1 && errno == EIO);
    close(m);

    // Typing for ever without reading the echo: the echo has a limit, it does not fill the kernel's memory.
    m = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK); grantpt(m); unlockpt(m); s = open(ptsname(m), O_RDWR | O_NOCTTY);
    char ek[4096]; for (int i = 0; i < 4096; i += 2) { ek[i] = 'a'; ek[i + 1] = 0x15; }
    for (int i = 0; i < 500; i++) if (write(m, ek, sizeof ek) <= 0) break;
    long echoed = 0, er; struct pollfd pe = {m, POLLIN, 0};
    while (poll(&pe, 1, 300) > 0 && (er = read(m, ek, sizeof ek)) > 0) echoed += er;
    check("unread echo is cut off, not kept", echoed > 0 && echoed < 200000);
    close(s); close(m);

    // Named local sockets: listen, connect, accept.
    char path[64]; snprintf(path, sizeof path, "/tmp/ptys.sock.%d", (int)getpid()); unlink(path);
    struct sockaddr_un a = {0}; a.sun_family = AF_UNIX; strcpy(a.sun_path, path);
    int cl = socket(AF_UNIX, SOCK_STREAM, 0);
    check("connect to a name nobody made", connect(cl, (struct sockaddr *)&a, sizeof a) == -1 && errno == ENOENT);
    int ls = socket(AF_UNIX, SOCK_STREAM, 0);
    check("bind and listen", bind(ls, (struct sockaddr *)&a, sizeof a) == 0 && listen(ls, 8) == 0);
    struct stat sb; check("the name is a socket", stat(path, &sb) == 0 && S_ISSOCK(sb.st_mode));
    check("and cannot be opened as a file", open(path, O_RDWR) == -1 && errno == ENXIO);
    int again = socket(AF_UNIX, SOCK_STREAM, 0);
    check("a name can be bound once", bind(again, (struct sockaddr *)&a, sizeof a) == -1 && errno == EADDRINUSE); close(again);
    struct pollfd pl = {ls, POLLIN, 0};
    check("nobody waiting yet", poll(&pl, 1, 0) == 0);
    check("connect", connect(cl, (struct sockaddr *)&a, sizeof a) == 0);
    int sv = poll(&pl, 1, 1000) == 1 ? accept(ls, 0, 0) : -1;
    check("accept", sv >= 0);
    write(cl, "ping", 4); long r1 = get(sv, b, 4); write(sv, "pong", 4);
    check("bytes go both ways", r1 == 4 && get(cl, b, 4) == 4 && !strcmp(b, "pong"));

    // An open file sent over the socket: the receiver writes into the sender's pipe.
    int pp[2]; pipe(pp);
    char cbuf[CMSG_SPACE(sizeof(int))]; memset(cbuf, 0, sizeof cbuf);
    struct iovec io = {"f", 1}; struct msghdr mh = {0}; mh.msg_iov = &io; mh.msg_iovlen = 1; mh.msg_control = cbuf; mh.msg_controllen = sizeof cbuf;
    struct cmsghdr *cm = CMSG_FIRSTHDR(&mh); cm->cmsg_level = SOL_SOCKET; cm->cmsg_type = SCM_RIGHTS; cm->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(cm), &pp[1], sizeof(int));
    write(cl, "ab", 2);   // bytes before the file may arrive with it; bytes after it must not
    long sent = sendmsg(cl, &mh, 0); close(pp[1]); write(cl, "z", 1);
    char rb[8], rc[CMSG_SPACE(sizeof(int))]; struct iovec ri = {rb, sizeof rb}; struct msghdr rh = {0};
    rh.msg_iov = &ri; rh.msg_iovlen = 1; rh.msg_control = rc; rh.msg_controllen = sizeof rc;
    long first = recvmsg(sv, &rh, 0);
    int passed = -1; cm = CMSG_FIRSTHDR(&rh);
    if (cm && cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS) memcpy(&passed, CMSG_DATA(cm), sizeof(int));
    rh.msg_controllen = sizeof rc; long second = recvmsg(sv, &rh, 0);
    check("an open file crosses the socket, with its own message", sent == 1 && first == 3 && second == 1 && rb[0] == 'z' && rh.msg_controllen == 0 && passed >= 0 && write(passed, "via", 3) == 3 && get(pp[0], b, 3) == 3 && !strcmp(b, "via"));
    close(passed); check("and closing it there closes the pipe", read(pp[0], b, 1) == 0);

    // Sockets sent over themselves and then closed are held by nobody; they must not pile up.
    int rings = 0;
    for (int i = 0; i < 400; i++) {
        int q[2]; if (socketpair(AF_UNIX, SOCK_STREAM, 0, q)) break;
        char cb2[CMSG_SPACE(2 * sizeof(int))]; memset(cb2, 0, sizeof cb2);
        struct iovec i2 = {"r", 1}; struct msghdr h2 = {0}; h2.msg_iov = &i2; h2.msg_iovlen = 1; h2.msg_control = cb2; h2.msg_controllen = sizeof cb2;
        struct cmsghdr *c2 = CMSG_FIRSTHDR(&h2); c2->cmsg_level = SOL_SOCKET; c2->cmsg_type = SCM_RIGHTS; c2->cmsg_len = CMSG_LEN(2 * sizeof(int));
        memcpy(CMSG_DATA(c2), q, 2 * sizeof(int));
        if (sendmsg(q[0], &h2, 0) == 1) rings++;
        close(q[0]); close(q[1]);
    }
    check("400 sockets sent over themselves and dropped leave room for more", rings == 400);

    close(sv); check("the far end closing is end of file", read(cl, b, 4) == 0);
    close(cl); close(ls);
    cl = socket(AF_UNIX, SOCK_STREAM, 0);
    check("nobody listening any more: refused", connect(cl, (struct sockaddr *)&a, sizeof a) == -1 && errno == ECONNREFUSED);
    close(cl); unlink(path);

    printf("ptys: %d/%d passed\n", total - bad, total);
    return bad != 0;
}
