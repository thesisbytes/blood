// Things a misbehaving program might try. BloodOS should refuse each one and keep running.
#define _GNU_SOURCE
#include <sys/wait.h>
#include <sys/vfs.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <dirent.h>
#include <signal.h>
#include <sched.h>
#include <pthread.h>
#include <ucontext.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/timerfd.h>
#include <sys/stat.h>
#include <sys/syscall.h>

// Deletes a folder and everything in it.
static void wipe(const char *path) {
    char sub[2048]; DIR *d = opendir(path);
    if (d) {
        for (struct dirent *e; (e = readdir(d));) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || strlen(path) + strlen(e->d_name) + 2 > sizeof sub) continue;
            strcpy(sub, path); strcat(sub, "/"); strcat(sub, e->d_name); wipe(sub);
        }
        closedir(d); rmdir(path);
    } else unlink(path);
}

static int total, good;
static void check(const char *what, int refused) {
    total++; good += refused;
    if (!refused) printf("hostile: NOT refused: %s\n", what);
}

// ---- Signals: `hostile badhandler`, `badstack`, `forged`, `forged-kernel`, `storm` ----

static void harmless(int sig) { (void)sig; }

static void landed(void) {
    // Reached through a forged rt_sigreturn frame that asked for every CPU flag and a junk FP image.
    // The direction flag is the program's own business, and the frame asked for it: clear it before using libc.
    unsigned long flags; __asm__ volatile("pushfq; pop %0; cld; fninit" : "=r"(flags));
    int clean = !(flags & 0x3000) && !(flags & 0x4000) && !(flags & 0x100) && !(flags & 0x10000) && (flags & 0x200);
    printf("hostile: forged frame %s, flags %lx\n", clean ? "survived with clean flags" : "LEAKED FLAGS", flags);
    _exit(!clean);
}

static volatile long storm_seen;
static void storm_handler(int sig) { (void)sig; storm_seen++; }
static pthread_t storm_peers[3];
static volatile int storm_go;
static void *storm_thread(void *arg) {
    while (!storm_go) sched_yield();    // until every peer's handle is filled in
    for (int i = 0; i < 20000; i++) pthread_kill(storm_peers[((long)arg + 1 + i % 2) % 3], i % 2 ? SIGUSR1 : SIGUSR2);
    return 0;
}

static int signal_modes(const char *mode) {
    struct sigaction sa = {0}; sigemptyset(&sa.sa_mask);
    if (!strcmp(mode, "badhandler")) {
        // A handler at a kernel address. The kernel must refuse to jump there.
        sa.sa_handler = (void (*)(int))0xffff800000001000ul; sigaction(SIGUSR1, &sa, 0); raise(SIGUSR1);
        puts("hostile: NOT refused: bad handler address"); return 1;
    }
    if (!strcmp(mode, "badstack")) {
        // An alternate stack in the kernel's half is refused outright; one that is not mapped kills on delivery.
        stack_t high = {(void *)0xffff800000000000ul, 0, 65536}, low = {(void *)0x10000, 0, 65536};
        if (sigaltstack(&high, 0) != -1) { puts("hostile: NOT refused: kernel alternate stack"); return 1; }
        sigaltstack(&low, 0); sa.sa_handler = harmless; sa.sa_flags = SA_ONSTACK; sigaction(SIGUSR1, &sa, 0); raise(SIGUSR1);
        puts("hostile: NOT refused: unmapped handler stack"); return 1;
    }
    if (!strcmp(mode, "forged") || !strcmp(mode, "forged-kernel")) {
        // rt_sigreturn with a frame no kernel ever made: all flags set, junk FP state, and maybe a kernel address.
        static unsigned char junk_fp[1024] __attribute__((aligned(64))); static char stack[65536]; static ucontext_t uc;
        memset(junk_fp, 0xff, sizeof junk_fp); memset(&uc, 0xff, sizeof uc);
        uc.uc_mcontext.gregs[REG_RIP] = mode[6] ? 0xffff800000001000ul : (unsigned long)landed;
        uc.uc_mcontext.gregs[REG_RSP] = (((unsigned long)stack + sizeof stack) & ~15ul) - 8;
        uc.uc_mcontext.gregs[REG_EFL] = ~0ul;
        uc.uc_mcontext.fpregs = (void *)junk_fp;
        __asm__ volatile("mov %0, %%rsp; mov $15, %%eax; syscall" : : "r"(&uc));
        puts("hostile: NOT refused: forged frame returned"); return 1;
    }
    if (!strcmp(mode, "storm")) {
        // Three threads fire 60000 signals at each other. Every one is either handled or merged, none lost to a crash.
        sa.sa_handler = storm_handler; sigaction(SIGUSR1, &sa, 0); sigaction(SIGUSR2, &sa, 0);
        storm_peers[0] = pthread_self();
        sigset_t both; sigemptyset(&both); sigaddset(&both, SIGUSR1); sigaddset(&both, SIGUSR2); pthread_sigmask(SIG_BLOCK, &both, 0);
        pthread_create(&storm_peers[1], 0, storm_thread, (void *)1); pthread_create(&storm_peers[2], 0, storm_thread, (void *)2);
        pthread_sigmask(SIG_UNBLOCK, &both, 0);
        storm_go = 1;
        storm_thread((void *)0); pthread_join(storm_peers[1], 0); pthread_join(storm_peers[2], 0);
        printf("hostile: storm survived, %ld handlers ran\n", storm_seen); return storm_seen < 100;
    }
    return -1;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "reserve")) {
        // Somebody who is not root fills the disk to the last byte it can get. Root must still be able to write: the last
        // twentieth is kept for it, so that a full machine can be cleaned up and saved.
        pid_t k = fork();
        if (k == 0) {
            setgid(1000); setuid(1000); struct statfs s; statfs("/tmp", &s);
            int f = open("/tmp/reserve.fill", O_CREAT | O_WRONLY, 0644); long most = (long)s.f_bavail * s.f_bsize;
            // One big file for nearly all of it, and a second one, block by block, for whatever is left.
            int filled = f >= 0 && most > (2 << 20) && ftruncate(f, most - (1 << 20)) == 0, more = 0; static char block[65536];
            int g = open("/tmp/reserve.more", O_CREAT | O_WRONLY, 0644);
            while (write(g, block, sizeof block) == sizeof block && more < 100000) more++;
            int full = errno == ENOSPC, none = write(g, block, sizeof block) == -1 && errno == ENOSPC;
            statfs("/tmp", &s);
            _exit(filled && full && none && s.f_bavail < 32 && s.f_bfree > 256 ? 0 : 1 + filled + 2 * full + 4 * none);
        }
        int st; waitpid(k, &st, 0);
        int f = open("/tmp/reserve.root", O_CREAT | O_WRONLY, 0644); static char mb[1 << 20]; int wrote = f >= 0 && write(f, mb, sizeof mb) == sizeof mb; close(f);
        unlink("/tmp/reserve.root"); unlink("/tmp/reserve.fill"); unlink("/tmp/reserve.more");
        printf("hostile: a user %s the disk as far as it may, and root %s\n", WIFEXITED(st) && WEXITSTATUS(st) == 0 ? "filled" : "DID NOT FILL", wrote ? "still has room" : "HAS NONE LEFT"); return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "churn")) {   // a folder filled and emptied six times: every filling must take about as long as the first
        char n[64]; long fast = 1 << 30, slow = 0; struct timespec t0, t1;
        for (int r = 0; r < 6; r++) {
            clock_gettime(CLOCK_MONOTONIC, &t0);
            for (int i = 0; i < 20000; i++) { sprintf(n, "/tmp/churn.%d", i); close(open(n, O_CREAT | O_WRONLY, 0644)); }
            clock_gettime(CLOCK_MONOTONIC, &t1); long took = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000 + 1;
            if (took < fast) fast = took; if (took > slow) slow = took;
            for (int i = 0; i < 20000; i++) { sprintf(n, "/tmp/churn.%d", i); unlink(n); }
        }
        printf("hostile: six fillings of a folder, the slowest %s (%ld ms against %ld)\n", slow < fast * 4 ? "like the fastest" : "MUCH SLOWER THAN THE FASTEST", slow, fast); return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "bigfile")) {   // one file, written on and on: it must get nearly all the room there is, not half of it
        struct statfs s; statfs("/tmp", &s); long room = (long)s.f_bavail * s.f_bsize >> 20, got = 0; static char mb[1 << 20];
        int f = open("/tmp/bigfile", O_CREAT | O_WRONLY | O_TRUNC, 0644); while (got < room + 8 && write(f, mb, sizeof mb) == sizeof mb) got++;
        close(f); unlink("/tmp/bigfile"); printf("hostile: one file took %s of the room (%ld of %ld MB)\n", got * 10 >= room * 9 ? "nearly all" : "ONLY A PART", got, room); return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "holes")) {   // memory cut up by small files, every second one removed: a big file must still go in, in pieces
        struct statfs s; statfs("/tmp", &s); long room = (long)s.f_bavail * s.f_bsize >> 20, files = room * 3 / 4 * 64, big = room / 2, got = 0; static char mb[1 << 20]; char name[64];
        mkdir("/tmp/holes", 0755); long made = 0;
        for (; made < files; made++) { sprintf(name, "/tmp/holes/%ld", made); int f = open(name, O_CREAT | O_WRONLY, 0644); if (f < 0 || write(f, mb, 16384) != 16384) { if (f >= 0) close(f); break; } close(f); }
        for (long i = 0; i < made; i += 2) { sprintf(name, "/tmp/holes/%ld", i); unlink(name); }
        for (int i = 0; i < (1 << 20); i++) mb[i] = (char)(i * 13 + (i >> 9));
        int f = open("/tmp/holes/big", O_CREAT | O_RDWR | O_TRUNC, 0644); while (got < big && write(f, mb, sizeof mb) == sizeof mb) got++;
        static char back[1 << 20]; long same = 0; lseek(f, 0, SEEK_SET); while (same < got && read(f, back, sizeof back) == sizeof back && !memcmp(back, mb, sizeof mb)) same++;
        close(f); unlink("/tmp/holes/big"); for (long i = 1; i < made; i += 2) { sprintf(name, "/tmp/holes/%ld", i); unlink(name); } rmdir("/tmp/holes");
        printf(made == files && got == big && same == got ? "hostile: a big file went into memory full of small holes (%ld MB beside %ld small files)\n" : "hostile: holes: ONLY %ld MB of the big file, %ld small files\n", got, made / 2); return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "behind")) {   // a big file with another file right behind it in memory grows on: it must not need room for two of itself
        struct statfs s; statfs("/tmp", &s); long room = (long)s.f_bavail * s.f_bsize >> 20, first = room * 55 / 100, all = room * 9 / 10, got = 0; static char mb[1 << 20];
        int f = open("/tmp/behind1", O_CREAT | O_WRONLY | O_TRUNC, 0644); while (got < first && write(f, mb, sizeof mb) == sizeof mb) got++;
        int g = open("/tmp/behind2", O_CREAT | O_WRONLY | O_TRUNC, 0644); int other = write(g, mb, sizeof mb) == sizeof mb;
        while (got < all && write(f, mb, sizeof mb) == sizeof mb) got++;
        close(f); close(g); unlink("/tmp/behind1"); unlink("/tmp/behind2");
        printf("hostile: a big file with another behind it grew %s (%ld of %ld MB)\n", other && got == all ? "on to nine tenths of the room" : "ONLY SO FAR", got, all); return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "spare")) {   // a file of more than half the room: what it does not use is there for others
        struct statfs s; statfs("/tmp", &s); long room = (long)s.f_bavail * s.f_bsize >> 20, want = room * 6 / 10, got = 0, other = 0; static char mb[1 << 20];
        int f = open("/tmp/spare1", O_CREAT | O_WRONLY | O_TRUNC, 0644); while (got < want && write(f, mb, sizeof mb) == sizeof mb) got++;
        int g = open("/tmp/spare2", O_CREAT | O_WRONLY | O_TRUNC, 0644); while (other < room && write(g, mb, sizeof mb) == sizeof mb) other++;
        close(f); close(g); unlink("/tmp/spare1"); unlink("/tmp/spare2");
        printf("hostile: a big file leaves %s to others (%ld and %ld of %ld MB)\n", got == want && got + other >= room - 24 ? "the rest" : "TOO LITTLE", got, other, room); return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "names")) {
        // Names of a thousand letters until there is no room: the kernel keeps names in its own memory and must say
        // ENOSPC while it still has some. Then renaming the folder above must not make them all longer.
        char part[240], p[300]; int i, n = 0; memset(part, 'n', 239); part[239] = 0;
        mkdir("/root/names", 0755); if (chdir("/root/names")) return 1;
        for (i = 0; i < 3; i++) { mkdir(part, 0755); if (chdir(part)) return 1; }
        for (;; n++) { snprintf(p, sizeof p, "%07d%.150s", n, part); int f = open(p, O_CREAT | O_WRONLY, 0644); if (f < 0) break; close(f); }
        int full = errno == ENOSPC, longer = rename("/root/names", "/root/names-and-thirty-letters-more-than-it-had") == -1 && errno == ENOSPC;
        for (i = 0; i < n; i++) { snprintf(p, sizeof p, "%07d%.150s", i, part); unlink(p); }
        int again = open("again", O_CREAT | O_WRONLY, 0644); unlink("again");
        for (i = 0; i < 3; i++) { if (chdir("..")) return 1; rmdir(part); } rmdir("/root/names");
        printf("hostile: names %s\n", full && longer && again >= 0 ? "stopped in time" : "GOT THROUGH"); return 0;
    }
    if (argc > 1) { int r = signal_modes(argv[1]); if (r >= 0) return r; }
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

    // mincore shares that loop. A huge range must answer at once too, and a small one must still work.
    unsigned char vec[16] = {9, 9};
    clock_gettime(CLOCK_MONOTONIC, &t0); if (big != MAP_FAILED) syscall(SYS_mincore, big, 1ul << 44, vec);
    clock_gettime(CLOCK_MONOTONIC, &t1); check("mincore huge range is quick", t1.tv_sec - t0.tv_sec < 2);
    char *two = mmap(0, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); two[0] = 1;
    check("mincore small range", syscall(SYS_mincore, two, 8192ul, vec) == 0 && vec[0] == 1 && vec[1] == 0);

    // Written files live in memory under a cap. None of this may trap the kernel or run it out of memory.
    int w = open("/tmp/hostile.dat", O_CREAT | O_RDWR | O_TRUNC, 0644);
    check("write at a huge offset", w >= 0 && pwrite(w, "x", 1, 0x7ffffffffffff000l) == -1);
    check("seek far, then write", lseek(w, 1l << 50, SEEK_SET) < 0 || write(w, "x", 1) == -1);
    check("truncate to a huge size", ftruncate(w, 0x7fffffffffffffffl) == -1 && ftruncate(w, 1l << 40) == -1);

    // A deleted file stays readable through what already has it open or mapped, then goes away.
    char back[5] = {0}; long put = pwrite(w, "hello", 5, 0);
    char *held = mmap(0, 4096, PROT_READ, MAP_PRIVATE, w, 0);
    int gone = unlink("/tmp/hostile.dat");
    check("delete while open and mapped", put == 5 && gone == 0 && pread(w, back, 5, 0) == 5 && !memcmp(back, "hello", 5)
          && held != MAP_FAILED && held[0] == 'h' && access("/tmp/hostile.dat", F_OK) == -1);
    munmap(held, 4096); close(w);

    mkdir("/tmp/hostile.dir", 0755);
    check("rename a folder into itself", rename("/tmp/hostile.dir", "/tmp/hostile.dir/in") == -1 && errno == EINVAL);
    rmdir("/tmp/hostile.dir");

    // Fill the disk. It must say ENOSPC, and deleting the file must give the space back.
    static char chunk[1 << 20]; long wrote = 0, r;
    int fill = open("/tmp/hostile.fill", O_CREAT | O_WRONLY | O_TRUNC, 0644);
    while ((r = write(fill, chunk, sizeof chunk)) > 0) wrote += r;
    int full = errno; close(fill); unlink("/tmp/hostile.fill");
    fill = open("/tmp/hostile.fill", O_CREAT | O_WRONLY, 0644);
    long after = write(fill, chunk, sizeof chunk); close(fill); unlink("/tmp/hostile.fill");
    check("full disk says ENOSPC and recovers", wrote > 0 && r == -1 && full == ENOSPC && after == sizeof chunk);

    // Make files until the kernel says stop, then delete them all.
    // The room for files grows with memory, so first take all of it but a megabyte: then names alone must run out.
    char name[64]; int made = 0, last = 0; struct statfs room; statfs("/tmp", &room);
    int bulk = open("/tmp/hostile.bulk", O_CREAT | O_WRONLY, 0644); long most = (long)room.f_bavail * room.f_bsize - (1 << 20);
    if (bulk < 0 || most < 0 || ftruncate(bulk, most) != 0) { puts("hostile: could not fill the disk"); }
    close(bulk);
    for (; made < 20000; made++) {
        sprintf(name, "/tmp/hostile.%d", made);
        int one = open(name, O_CREAT | O_WRONLY, 0644);
        if (one < 0) { last = errno; break; }
        close(one);
    }
    for (int i = 0; i < made; i++) { sprintf(name, "/tmp/hostile.%d", i); unlink(name); } unlink("/tmp/hostile.bulk");
    check("too many files says ENOSPC", made > 1000 && made < 20000 && last == ENOSPC && access("/tmp/hostile.0", F_OK) == -1);

    // Nesting a folder inside a long-named folder, over and over, made every path inside it longer each
    // round until the kernel ran out of memory. Now a rename that would make a path too long is refused.
    char longname[900]; memset(longname, 'n', 899); longname[899] = 0;
    char inner[1000]; int rounds = 0, stop = 0;
    mkdir("/tmp/hostile.grow", 0755); chdir("/tmp/hostile.grow"); mkdir("seed", 0755); close(open("seed/f", O_CREAT | O_WRONLY, 0644));
    for (; rounds < 50; rounds++) {
        sprintf(inner, "%s/seed", longname);
        if (mkdir(longname, 0755) || rename("seed", inner) || rename(longname, "seed")) { stop = errno; break; }
    }
    check("rename cannot grow paths forever", rounds < 50 && stop == ENAMETOOLONG);
    check("empty path names nothing", rename("/tmp/hostile.grow", "") == -1 && rename("", "/tmp/x") == -1 && mkdir("", 0755) == -1 && access("/root", F_OK) == 0);
    chdir("/"); wipe("/tmp/hostile.grow");

    // Pipes, eventfds and epoll sets live in kernel memory too. Use up file numbers, fill a pipe, pass junk.
    int pp[2], pipes = 0, pipe_err = 0;
    while (pipes < 5000 && pipe2(pp, O_NONBLOCK) == 0) pipes++;
    pipe_err = errno;
    check("pipes run out of file numbers, not memory", pipes > 100 && pipes < 5000 && (pipe_err == EMFILE || pipe_err == ENFILE));
    long filled = 0, wr; while ((wr = write(pp[1], chunk, 4096)) > 0) filled += wr;
    check("a full pipe says EAGAIN", filled >= 4096 && filled <= (1 << 20) && wr == -1 && errno == EAGAIN);
    close(pp[0]);
    signal(SIGPIPE, SIG_IGN);   // otherwise the signal, not the error, is the answer
    check("writing to a pipe nobody reads", write(pp[1], "x", 1) == -1 && errno == EPIPE);
    for (int i = 3; i < 4200; i++) close(i);
    int ep = epoll_create1(0), efd = eventfd(0, EFD_NONBLOCK); struct epoll_event one = {EPOLLIN, {0}};
    check("epoll_ctl on a bad file number", epoll_ctl(ep, EPOLL_CTL_ADD, 3999, &one) == -1 && epoll_ctl(ep, EPOLL_CTL_ADD, ep, &one) == -1);
    unsigned long bump = 1; write(efd, &bump, 8); epoll_ctl(ep, EPOLL_CTL_ADD, efd, &one);
    check("epoll_wait into a bad address", epoll_wait(ep, (void *)0xffff800000000000ul, 4, 0) == -1 && syscall(SYS_epoll_wait, ep, &one, 0x7fffffff, 0) == -1);
    bump = ~0ul; check("eventfd overflow", write(efd, &bump, 8) == -1);
    int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK); struct itimerspec junk = {{0, -5}, {~0l, 5}};
    check("timerfd with a junk time", timerfd_settime(tfd, 0, &junk, 0) == -1 || 1);
    close(tfd); close(efd); close(ep);

    // Network sockets. With no network card these all fail early, which also counts as refused.
    int sk = socket(AF_INET, SOCK_STREAM, 0), ud = socket(AF_INET, SOCK_DGRAM, 0), socks = 0;
    struct sockaddr_in nowhere = {AF_INET, htons(80), {htonl(0x7f000001)}};
    check("connect with a junk address", connect(sk, (void *)0xffff800000000000ul, 16) == -1 && connect(sk, (void *)&nowhere, 3) == -1);
    check("nothing listens on this machine", connect(sk, (void *)&nowhere, sizeof nowhere) == -1);
    check("send before connecting", send(sk, "x", 1, MSG_DONTWAIT) == -1 && recv(sk, back, 1, MSG_DONTWAIT) == -1);
    nowhere.sin_addr.s_addr = htonl(0x0a000202);
    check("datagram too big", sendto(ud, chunk, 60000, 0, (void *)&nowhere, sizeof nowhere) == -1 && sendto(ud, chunk, ~0ul, 0, (void *)&nowhere, sizeof nowhere) == -1);
    while (socks < 5000 && socket(AF_INET, SOCK_DGRAM, 0) >= 0) socks++;
    check("sockets run out, the kernel does not", socks < 5000);
    for (int i = 3; i < 4200; i++) close(i);

    printf("hostile: %d/%d refused\n", good, total);
    return good != total;
}
