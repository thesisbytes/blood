// Pipes, socket pairs, eventfd, timerfd and epoll, including edge-triggered wakeups from another thread.
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <poll.h>
#include <pthread.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/timerfd.h>
#include <sys/socket.h>

static int fail(const char *what) { printf("events: FAILED at %s (errno %d)\n", what, errno); return 1; }
static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static int wake;
static void *later(void *arg) { usleep(50000); unsigned long one = 1; write(wake, &one, 8); return arg; }

int main(void) {
    char buf[64]; struct epoll_event ev, got[8]; unsigned long n;
    int p[2]; if (pipe2(p, O_NONBLOCK)) return fail("pipe2");
    if (read(p[0], buf, 8) != -1 || errno != EAGAIN) return fail("empty pipe says EAGAIN");
    if (write(p[1], "ping", 4) != 4 || read(p[0], buf, 8) != 4 || memcmp(buf, "ping", 4)) return fail("pipe round trip");
    close(p[1]); if (read(p[0], buf, 8) != 0) return fail("pipe end of file");

    int s[2]; if (socketpair(AF_UNIX, SOCK_STREAM, 0, s)) return fail("socketpair");
    if (send(s[0], "over", 4, 0) != 4 || recv(s[1], buf, 8, 0) != 4 || send(s[1], "back", 4, 0) != 4 || recv(s[0], buf, 8, 0) != 4 || memcmp(buf, "back", 4)) return fail("socket pair both ways");
    struct pollfd pf = {s[1], POLLIN, 0}; if (poll(&pf, 1, 0) != 0) return fail("poll on quiet socket");
    close(s[0]); if (poll(&pf, 1, 0) != 1 || !(pf.revents & POLLHUP) || recv(s[1], buf, 8, 0) != 0) return fail("socket hang-up");

    int ep = epoll_create1(0); wake = eventfd(0, EFD_NONBLOCK); int tick = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
    if (ep < 0 || wake < 0 || tick < 0) return fail("create");
    ev.events = EPOLLIN | EPOLLET; ev.data.u64 = 111; if (epoll_ctl(ep, EPOLL_CTL_ADD, wake, &ev)) return fail("epoll add eventfd");
    ev.events = EPOLLIN; ev.data.u64 = 222; if (epoll_ctl(ep, EPOLL_CTL_ADD, tick, &ev)) return fail("epoll add timer");
    if (epoll_ctl(ep, EPOLL_CTL_ADD, tick, &ev) != -1 || errno != EEXIST) return fail("double add");

    long t0 = ms(); if (epoll_wait(ep, got, 8, 100) != 0) return fail("quiet epoll returns 0");
    long waited = ms() - t0; if (waited < 90 || waited > 400) { printf("events: 100 ms timeout took %ld ms\n", waited); return fail("timeout length"); }

    pthread_t th; pthread_create(&th, 0, later, 0);
    t0 = ms(); if (epoll_wait(ep, got, 8, 5000) != 1 || got[0].data.u64 != 111) return fail("woken by another thread");
    if (ms() - t0 > 1000) return fail("wake-up was slow");
    // Edge-triggered and never read: it must not fire again until it is written again.
    if (epoll_wait(ep, got, 8, 50) != 0) return fail("edge-triggered fired twice");
    n = 5; write(wake, &n, 8); if (epoll_wait(ep, got, 8, 50) != 1) return fail("edge-triggered rearms on a write");
    if (read(wake, &n, 8) != 8 || n != 6) return fail("eventfd adds up");
    pthread_join(th, 0);

    struct itimerspec its = {{0, 20000000}, {0, 30000000}}; if (timerfd_settime(tick, 0, &its, 0)) return fail("timerfd_settime");
    if (epoll_wait(ep, got, 8, 1000) != 1 || got[0].data.u64 != 222) return fail("timer fires");
    usleep(100000); if (read(tick, &n, 8) != 8 || n < 3 || n > 8) { printf("events: %lu ticks\n", n); return fail("timer repeats"); }
    close(tick); if (epoll_wait(ep, got, 8, 60) != 0) return fail("closed timer is forgotten");
    puts("events: all good"); return 0;
}
