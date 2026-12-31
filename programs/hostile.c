// Things a misbehaving program might try. BloodOS should refuse each one and keep running.
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/syscall.h>

static int total, good;
static void check(const char *what, int refused) {
    total++; good += refused;
    if (!refused) printf("hostile: NOT refused: %s\n", what);
}

int main(int argc, char **argv) {
    // `hostile jump`: run code from a page that isn't executable. Linux kills the program; it must not fault forever.
    if (argc > 1 && !strcmp(argv[1], "jump")) {
        unsigned char *p = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        p[0] = 0xc3; ((void (*)(void))p)();
        puts("hostile: NOT refused: ran code from a no-exec page"); return 1;
    }

    // A CPU flag (NT) that makes the kernel's return-to-program instruction fault if it leaks in.
    __asm__ volatile("pushfq; orq $0x4000, (%rsp); popfq");
    long pid = syscall(SYS_getpid);
    __asm__ volatile("pushfq; andq $~0x4000, (%rsp); popfq");
    check("NT flag across a system call", pid > 0);

    // Thread pointers and stacks outside any address a program can own.
    check("arch_prctl bad thread pointer", syscall(SYS_arch_prctl, 0x1002, 0x8000000000000000ul) == -1);
    check("clone bad thread pointer", syscall(SYS_clone, 0x80100ul, 0x1000ul, 0, 0, 0xffff800000000000ul) == -1);
    check("clone bad stack", syscall(SYS_clone, 0x100ul, 0xffff800000001000ul, 0, 0, 0) == -1);
    unsigned long c3[11] = {0x100, 0, 0, 0, 0, ~0ul, ~0ul, 0};
    check("clone3 stack overflow", syscall(435, c3, sizeof c3) == -1);

    // Memory requests whose arithmetic overflows.
    check("mprotect overflow", syscall(SYS_mprotect, 0x1000ul, ~0ul, PROT_READ) == -1);
    check("munmap overflow", syscall(SYS_munmap, 0x5ffffffff000ul, ~0ul - 0xfff) == -1);
    check("madvise overflow", syscall(SYS_madvise, -4096l, 8192ul, MADV_DONTNEED) == -1);
    check("mmap too big", mmap(0, 0x5ffffffff000ul, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == MAP_FAILED);
    int fd = open("/proc/self/exe", O_RDONLY);
    check("mmap bad offset", fd >= 0 && (void *)syscall(SYS_mmap, 0, 4096, PROT_READ, MAP_PRIVATE, fd, 0xfffffffffffff000ul) == MAP_FAILED);

    // File numbers big enough to eat the kernel's memory.
    check("dup2 huge", dup2(1, 0x7fffffff) == -1);
    check("fcntl dup huge", fcntl(1, F_DUPFD, 0x7fffffff) == -1);

    // getcwd into a buffer that is too small must not write past it.
    char buf[8]; memset(buf, 'x', sizeof buf);
    check("getcwd small buffer", syscall(SYS_getcwd, buf, 2) == -1 && buf[2] == 'x' && buf[7] == 'x');

    struct timespec bad = {0, -1};
    check("nanosleep bad time", nanosleep(&bad, 0) == -1);

    // An unaligned mprotect used to leave a mapping starting mid-page, and touching that page trapped the kernel.
    char *half = mmap(0, 8192, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    long un = syscall(SYS_mprotect, half + 0x800, 0x100ul, PROT_READ | PROT_WRITE);
    if (un == 0) half[0x900] = 1;
    check("mprotect unaligned", un == -1 && errno == EINVAL);

    // Seeking forward until the position overflows trapped the kernel.
    long to = 0; for (int i = 0; i < 4; i++) to = syscall(SYS_lseek, fd, 0x7ffffffffffffffful, SEEK_CUR);
    check("lseek overflow", to == -1);

    // The kernel walked a huge empty reservation one page at a time, deaf to Ctrl-C. Linux answers at once.
    struct timespec t0, t1; char *big = mmap(0, 1ul << 44, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    clock_gettime(CLOCK_MONOTONIC, &t0); if (big != MAP_FAILED) syscall(SYS_msync, big, 1ul << 44, MS_ASYNC);
    clock_gettime(CLOCK_MONOTONIC, &t1); check("msync huge range is quick", t1.tv_sec - t0.tv_sec < 2);

    printf("hostile: %d/%d refused\n", good, total);
    return good != total;
}
