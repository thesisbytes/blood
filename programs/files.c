// Writable files: `files make` builds a small tree, `files check` (a separate run) finds it again and
// takes it apart, `files read PATH` prints a file. Proves files outlive the program that wrote them.
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/mman.h>

static int fail(const char *what) { printf("files: FAILED at %s\n", what); return 1; }

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "";
    char buf[256] = {0};
    if (!strcmp(mode, "read") && argc > 2) {
        int fd = open(argv[2], O_RDONLY); if (fd < 0) return fail("open");
        long n = read(fd, buf, sizeof buf - 1); if (n < 0) return fail("read");
        printf("files: %s holds [%.*s]\n", argv[2], (int)n, buf); return 0;
    }
    if (!strcmp(mode, "make")) {
        if (mkdir("/tmp/t", 0755)) return fail("mkdir");
        int fd = open("/tmp/t/a.txt", O_CREAT | O_EXCL | O_WRONLY, 0644); if (fd < 0) return fail("create");
        if (write(fd, "alpha\n", 6) != 6) return fail("write");
        close(fd);
        fd = open("/tmp/t/a.txt", O_WRONLY | O_APPEND); if (fd < 0 || write(fd, "beta\n", 5) != 5) return fail("append");
        close(fd); fd = open("/tmp/t/a.txt", O_WRONLY);   // not the append one: there pwrite appends, on Linux and here
        if (pwrite(fd, "Z", 1, 100) != 1) return fail("pwrite past the end");
        close(fd);
        if (open("/tmp/t/a.txt", O_CREAT | O_EXCL | O_WRONLY, 0644) != -1) return fail("O_EXCL on an existing file");
        if (rename("/tmp/t/a.txt", "/tmp/t/b.txt")) return fail("rename");
        if (symlink("b.txt", "/tmp/t/link")) return fail("symlink");
        umask(077); if (umask(077) != 077) return fail("umask says what it was");
        if (fork() == 0) { umask(0); _exit(0); }
        wait(0); if (umask(077) != 077) return fail("umask of a child is its own");
        struct stat pm; close(open("/tmp/t/p.txt", O_CREAT | O_WRONLY, 0666)); mkdir("/tmp/t/pd", 0777);
        if (stat("/tmp/t/p.txt", &pm) || (pm.st_mode & 0777) != 0600) return fail("umask on a file");
        if (stat("/tmp/t/pd", &pm) || (pm.st_mode & 0777) != 0700) return fail("umask on a folder");
        if (unlink("/tmp/t/p.txt") || rmdir("/tmp/t/pd")) return fail("remove");
        struct stat st; if (stat("/tmp/t/link", &st) || st.st_size != 101 || !S_ISREG(st.st_mode)) return fail("stat");
        int seen = 0; DIR *d = opendir("/tmp/t"); if (!d) return fail("opendir");
        for (struct dirent *e; (e = readdir(d));) seen += !strcmp(e->d_name, "b.txt") + !strcmp(e->d_name, "link");
        if (seen != 2) return fail("readdir");
        puts("files: made"); return 0;
    }
    if (!strcmp(mode, "check")) {
        int fd = open("/tmp/t/link", O_RDWR); if (fd < 0) return fail("open after the writer exited");
        if (read(fd, buf, sizeof buf) != 101) return fail("size");
        if (memcmp(buf, "alpha\nbeta\n", 11) || buf[11] || buf[99] || buf[100] != 'Z') return fail("contents");
        if (ftruncate(fd, 5)) return fail("truncate");
        char *m = mmap(0, 4096, PROT_READ, MAP_PRIVATE, fd, 0);
        if (m == MAP_FAILED || memcmp(m, "alpha", 5) || m[5]) return fail("mmap");
        if (ftruncate(fd, 8) || pread(fd, buf, 8, 0) != 8 || buf[5] || buf[7]) return fail("regrow is zero-filled");
        close(fd);
        if (rmdir("/tmp/t") != -1) return fail("rmdir of a full folder");
        if (unlink("/tmp/t/link") || unlink("/tmp/t/b.txt") || rmdir("/tmp/t")) return fail("remove");
        if (access("/tmp/t", F_OK) != -1) return fail("still there");
        puts("files: persisted and removed"); return 0;
    }
    puts("usage: files make | check | read PATH"); return 2;
}
