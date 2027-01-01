// fork without copying (docs/fork.md), checked the same way on Linux and on BloodOS: after a fork each side must see its
// own memory exactly as if every page had been copied.
//   cow            runs every check; "cow: N/N passed" at the end
//   cow many       forks 200 times from a process holding 64 MB, and says how long it took
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/wait.h>
#define P 4096
static int passed, total;
static void check(const char *what, int ok) { total++; if (ok) passed++; else printf("cow: FAILED: %s (errno %d)\n", what, errno); }
static int kid(int (*f)(void)) { fflush(stdout); pid_t k = fork(); if (k == 0) _exit(f()); int st; waitpid(k, &st, 0); return WIFEXITED(st) ? WEXITSTATUS(st) : 255; }
static unsigned char *m; static long pages = 300; static int pipefd[2];
static int sees_parent(void) { for (long i = 0; i < pages; i++) if (m[i * P] != (unsigned char)(i * 3)) return 0; return 1; }
static int writes(void) { for (long i = 0; i < pages; i++) m[i * P + 1] = 'c'; for (long i = 0; i < pages; i++) if (m[i * P + 1] != 'c' || m[i * P] != (unsigned char)(i * 3)) return 0; return 1; }
static int waits_then_looks(void) { char c; read(pipefd[0], &c, 1); for (long i = 0; i < pages; i++) if (m[i * P + 2] != 0) return 0; return 1; }   // the parent wrote meanwhile
static int grandchild_writes(void) { m[5] = 'g'; return m[5] == 'g' && m[7] == 'k'; }
static int forks_again(void) { m[7] = 'k'; return kid(grandchild_writes) == 1 && m[5] != 'g' && m[7] == 'k'; }
static int kernel_writes(void) { int p[2]; pipe(p); write(p[1], "KERNEL", 6); return read(p[0], m + 10 * P + 100, 6) == 6 && !memcmp(m + 10 * P + 100, "KERNEL", 6); }
static int protects(void) { if (mprotect(m, 4 * P, PROT_READ) || mprotect(m, 4 * P, PROT_READ | PROT_WRITE)) return 0; m[3 * P + 9] = 'p'; return m[3 * P + 9] == 'p'; }
static int moves(void) { unsigned char *n = mremap(m + 20 * P, 8 * P, 64 * P, MREMAP_MAYMOVE); if (n == MAP_FAILED) return 0; n[11] = 'm'; return n[11] == 'm' && n[0] == (unsigned char)(20 * 3) && n[5 * P] == (unsigned char)(25 * 3) && n[40 * P] == 0; }
static int stack_and_heap(void) { static int global = 5; int local = 6; int *heap = malloc(sizeof *heap); *heap = 7; fflush(stdout); pid_t k = fork();
    if (k == 0) { global = 50; local = 60; *heap = 70; _exit(global + local + *heap == 180); } int st; waitpid(k, &st, 0); return WEXITSTATUS(st) == 1 && global == 5 && local == 6 && *heap == 7; }
static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    if (argc > 1 && !strcmp(argv[1], "many")) {
        long n = 64 << 20; char *b = malloc(n); memset(b, 'x', n); long t = now_ms(); int ok = 1;
        for (int i = 0; i < 200; i++) { pid_t k = fork(); if (k == 0) { b[i * P] = 'y'; _exit(b[i * P] == 'y'); } int st; waitpid(k, &st, 0); ok &= WEXITSTATUS(st) == 1 && b[i * P] == 'x'; }
        printf("cow: 200 forks of 64 MB %s, in %ld ms\n", ok ? "right" : "WRONG", now_ms() - t); return !ok;
    }
    if (argc > 1 && !strcmp(argv[1], "after")) {   // writing all of it after a child has come and gone, 40 times: how long, and is every byte right
        long n = 64 << 20; char *b = malloc(n); memset(b, 'x', n); long t = now_ms(); int ok = 1;
        for (int i = 0; i < 40; i++) { pid_t k = fork(); if (k == 0) _exit(0); int st; waitpid(k, &st, 0); memset(b, 'a' + i % 20, n); ok &= b[0] == 'a' + i % 20 && b[n - 1] == 'a' + i % 20 && b[n / 2 + 4095] == 'a' + i % 20; }
        printf("cow: 40 times fork, then write 64 MB: %s, in %ld ms\n", ok ? "right" : "WRONG", now_ms() - t); return !ok;
    }
    m = mmap(0, pages * P, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    for (long i = 0; i < pages; i++) m[i * P] = (unsigned char)(i * 3);
    check("a child sees what the parent had", kid(sees_parent));
    check("what a child writes is its own", kid(writes) && m[P + 1] == 0 && m[299 * P + 1] == 0);
    pipe(pipefd); fflush(stdout); pid_t k = fork(); if (k == 0) _exit(waits_then_looks());
    for (long i = 0; i < pages; i++) m[i * P + 2] = 'P'; write(pipefd[1], "x", 1); int st; waitpid(k, &st, 0);
    check("what the parent writes after the fork the child does not see", WEXITSTATUS(st) == 1 && m[2] == 'P');
    check("a fork of a fork: each of three has its own", kid(forks_again) && m[5] != 'g' && m[7] != 'k');
    check("a system call writing into a shared page writes into the caller's own", kid(kernel_writes) && memcmp(m + 10 * P + 100, "KERNEL", 6) != 0);
    check("mprotect back and forth, then a write, in the child only", kid(protects) && m[3 * P + 9] != 'p');
    check("mremap in the child moves its own view", kid(moves) && m[20 * P + 11] != 'm' && m[20 * P] == (unsigned char)(20 * 3));
    check("globals, the stack and the heap", stack_and_heap());
    // both sides write the same page, many times over
    int good = 1;
    for (int round = 0; round < 50 && good; round++) {
        fflush(stdout); k = fork(); if (k == 0) { for (int i = 0; i < 100; i++) m[50 * P + i] = 'c'; _exit(m[50 * P + 99] == 'c' && m[50 * P + 200] == (unsigned char)round); }
        m[50 * P + 200] = (unsigned char)(round + 1); for (int i = 0; i < 100; i++) m[50 * P + i] = 'p';
        waitpid(k, &st, 0); good = WEXITSTATUS(st) == 1 && m[50 * P + 99] == 'p';
    }
    check("both sides writing one page, 50 times", good);
    // a child that ends without writing gives everything back: the parent can still write all of it
    fflush(stdout); k = fork(); if (k == 0) _exit(0); waitpid(k, &st, 0);
    for (long i = 0; i < pages; i++) m[i * P + 3] = 'z';
    check("after the child is gone the parent has its pages to itself", m[299 * P + 3] == 'z' && m[299 * P] == (unsigned char)(299 * 3));
    printf("cow: %d/%d passed\n", passed, total); return passed != total;
}
