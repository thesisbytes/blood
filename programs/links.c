// Hard links (docs/links.md), checked the same way on Linux and on BloodOS, in /tmp where BloodOS allows them.
//   links              the fixed checks; "links: N/N passed"
//   links rand SEED N  N random steps with three names in two folders; all the answers together make one number,
//                      which must be the one Linux gives for the same seed
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
static int passed, total; static char top[64];
static void check(const char *what, int ok) { total++; if (ok) passed++; else printf("links: FAILED: %s (errno %d)\n", what, errno); }
static char *at(const char *name) { static char b[4][200]; static int i; i = (i + 1) % 4; snprintf(b[i], 200, "%s/%s", top, name); return b[i]; }
static long nlink(const char *name) { struct stat s; return stat(at(name), &s) ? -1 : (long)s.st_nlink; }
static int listed(const char *dir, const char *want) { DIR *d = opendir(at(dir)); int n = 0; for (struct dirent *e; d && (e = readdir(d));) if (!strcmp(e->d_name, want)) n++; if (d) closedir(d); return n; }
static void put(const char *name, const char *text) { int f = open(at(name), O_CREAT | O_WRONLY | O_TRUNC, 0644); write(f, text, strlen(text)); close(f); }
static int holds(const char *name, const char *text) { char b[64] = ""; int f = open(at(name), O_RDONLY); if (f < 0) return 0; read(f, b, 63); close(f); return !strcmp(b, text); }
static long number(const char *dir, const char *name) { DIR *d = opendir(at(dir)); struct dirent *e; long r = -1; while (d && (e = readdir(d))) if (!strcmp(e->d_name, name)) r = e->d_ino; if (d) closedir(d); return r; }
// Random work with files and symbolic links that lead to each other, to a folder and to nothing; every answer and what
// every name is afterwards, in one number. As root, Linux gives the same one.
static int sym(long seed, long N) {unsigned long s=88172645463325252ul^(seed*2654435761ul),h=1469598103934665603ul;char n[8][16],b[300];
 mkdir("/tmp/lsr",0755);chdir("/tmp/lsr");mkdir("d",0755);mkdir("e",0755);for(int i=0;i<8;i++)sprintf(n[i],"%s/%c",i<4?"d":"e",'a'+i%4);
 for(long i=0;i<N;i++){s^=s<<13;s^=s>>7;s^=s<<17;int x=(s>>8)%8,y=(s>>16)%8,w=(s>>24)%12;long r=0;errno=0;
  if(w<2){int f=open(n[x],O_CREAT|O_WRONLY,0644);r=f<0?-1:1;if(f>=0){char k='A'+i%26;pwrite(f,&k,1,i%3);close(f);}}
  else if(w<4){sprintf(b,(s>>40)%3==0?"../%s":(s>>40)%3==1?"/tmp/lsr/%s":"%s",n[y]);if((s>>44)%9==0)strcpy(b,"../d");if((s>>44)%9==1)strcpy(b,"gone");r=symlink(b,n[x])?-1:1;}
  else if(w<7)r=link(n[x],n[y])?-1:1;else if(w==7)r=linkat(AT_FDCWD,n[x],AT_FDCWD,n[y],AT_SYMLINK_FOLLOW)?-1:1;
  else if(w<10)r=unlink(n[x])?-1:1;else if(w==10)r=rename(n[x],n[y])?-1:1;
  else{memset(b,0,300);r=readlink(n[x],b,299);if(r<0)r=-1;for(char*q=b;*q;q++)r=r*31+*q;}
  h=(h^(unsigned long)r)*1099511628211ul;
  for(int j=0;j<8;j++){struct stat t;long q=lstat(n[j],&t)?-1:(long)t.st_nlink*100000+(t.st_mode>>12)*1000+t.st_size;h=(h^(unsigned long)q)*1099511628211ul;q=stat(n[j],&t)?-1:S_ISDIR(t.st_mode)?5:(long)t.st_nlink*1000+t.st_size;h=(h^(unsigned long)q)*1099511628211ul;}}
 for(int j=0;j<8;j++)unlink(n[j]);unlink("d/gone");unlink("e/gone");rmdir("d");rmdir("e");chdir("/");printf("links: sym %ld %ld %016lx%s\n",seed,N,h,rmdir("/tmp/lsr")?" LEFT":"");
    return 0;
}

int main(int argc, char **argv) {
    if (argc > 3 && !strcmp(argv[1], "sym")) return sym(atol(argv[2]), atol(argv[3]));
    snprintf(top, sizeof top, "/tmp/links.%d", (int)getpid());
    if (argc > 1 && !strcmp(argv[1], "through")) {   // a path through something that is not a folder: what Linux says, call by call
        int right = 0, all = 0; struct stat st; char b[64], *none[] = { 0 };
        #define IS(call, want) do { errno = 0; long r_ = (long)(call); all++; if (r_ == -1 && errno == (want)) right++; else printf("links: through: %s gave %ld, errno %d\n", #call, r_, errno); } while (0)
        #define OK(call) do { errno = 0; long r_ = (long)(call); all++; if (r_ >= 0) right++; else printf("links: through: %s failed, errno %d\n", #call, errno); } while (0)
        mkdir(top, 0755); mkdir(at("d"), 0755); put("d/f", "f"); symlink("f", at("d/s")); symlink("loop", at("d/loop")); mkdir(at("d/sub"), 0755); chdir(at("d"));
        IS(open("f/", O_RDONLY), ENOTDIR); IS(open("f/x", O_RDONLY), ENOTDIR); IS(open("f/x", O_CREAT | O_WRONLY, 0644), ENOTDIR);
        IS(stat("f/", &st), ENOTDIR); IS(stat("f/.", &st), ENOTDIR); IS(stat("f/..", &st), ENOTDIR); IS(lstat("f/", &st), ENOTDIR); IS(stat("f/x/y", &st), ENOTDIR);
        IS(access("f/", F_OK), ENOTDIR); IS(chmod("f/", 0600), ENOTDIR); IS(truncate("f/", 0), ENOTDIR); IS(readlink("f/", b, sizeof b), ENOTDIR);
        IS(unlink("f/"), ENOTDIR); IS(unlink("f/."), ENOTDIR); IS(rmdir("f/"), ENOTDIR); IS(mkdir("f/new", 0755), ENOTDIR); IS(rename("f/", "g"), ENOTDIR); IS(rename("sub", "f/in"), ENOTDIR);
        IS(link("f/", "h"), ENOTDIR); IS(link("f", "f/h"), ENOTDIR); IS(symlink("x", "f/l"), ENOTDIR); IS(chdir("f/"), ENOTDIR); IS(execve("f/", none, none), ENOTDIR);
        IS(stat("s/", &st), ENOTDIR); IS(stat("s/x", &st), ENOTDIR); IS(unlink("s/"), ENOTDIR);
        IS(open("loop", O_RDONLY), ELOOP); IS(stat("loop", &st), ELOOP); IS(stat("loop/x", &st), ELOOP); IS(open("loop/x", O_CREAT | O_WRONLY, 0644), ELOOP); IS(chdir("loop"), ELOOP);
        IS(stat("nothere/x", &st), ENOENT); IS(stat("nothere/", &st), ENOENT); IS(stat("sub/nothere/..", &st), ENOENT);
        OK(lstat("loop", &st)); OK(lstat("s", &st)); OK(stat("s", &st)); OK(stat("sub/", &st)); OK(stat("sub/.", &st)); OK(stat("sub/..", &st)); OK(stat("sub/../f", &st)); OK(stat("./f", &st)); OK(stat(".//f", &st));
        OK(mkdir("made/", 0755)); OK(rmdir("made/")); OK(open("sub/", O_RDONLY));
        all++; right += holds("d/f", "f") && !lstat("s", &st) && !lstat("f", &st) && st.st_size == 1;      // and after all that, the file is as it was
        chdir("/"); unlink(at("d/f")); unlink(at("d/s")); unlink(at("d/loop")); rmdir(at("d/sub")); rmdir(at("d")); rmdir(top);
        printf("links: through %d of %d right\n", right, all); return right != all;
    }
    if (argc > 1 && !strcmp(argv[1], "shut")) {   // a folder closed to the caller: what is in it and what is not get the same answer
        mkdir(top, 0755); mkdir(at("d"), 0700); mkdir(at("d/dir"), 0755); put("d/f", "f"); symlink("f", at("d/lf")); symlink("dir", at("d/ld")); symlink("loop", at("d/loop")); chmod(top, 0755); fflush(stdout);
        pid_t who = fork(); if (who == 0) {
            static const char *first[] = { "f", "dir", "none", "lf", "ld", "loop" }, *then[] = { "", "/", "/x", "/..", "/../.." }; struct stat st; char n[64], b[64]; int told = 0;
            setgid(1000); setuid(1000); chdir(top);
            for (int i = 0; i < 6; i++) for (int j = 0; j < 5; j++) {
                snprintf(n, sizeof n, "d/%s%s", first[i], then[j]);
                #define SAME(call) do { errno = 0; if ((call) != -1 || errno != EACCES) { if (told++ < 5) printf("links: shut: %s on %s, errno %d\n", #call, n, errno); } } while (0)
                SAME(stat(n, &st)); SAME(lstat(n, &st)); SAME(open(n, O_RDONLY)); SAME(open(n, O_CREAT | O_WRONLY, 0644)); SAME(access(n, F_OK)); SAME(unlink(n)); SAME(rmdir(n)); SAME(mkdir(n, 0755)); SAME(chdir(n)); SAME(chmod(n, 0777)); SAME(truncate(n, 0));
                SAME(readlink(n, b, sizeof b)); SAME(rename(n, "/tmp/stolen")); SAME(link(n, "/tmp/stolen")); SAME(symlink("x", n)); char *none[] = { 0 }; SAME(execve(n, none, none));
            }
            fflush(stdout); _exit(told > 99 ? 99 : told);
        }
        int how; waitpid(who, &how, 0); unlink(at("d/f")); unlink(at("d/lf")); unlink(at("d/ld")); unlink(at("d/loop")); rmdir(at("d/dir")); rmdir(at("d")); rmdir(top);
        printf("links: shut: %d of 480 answers tell what is in a closed folder\n", WEXITSTATUS(how)); return 0;
    }
    setvbuf(stdout, 0, _IONBF, 0);
    if (argc > 1 && !strcmp(argv[1], "pair")) { int f = open("/tmp/pair1", O_CREAT | O_WRONLY, 0644); write(f, "p", 1); close(f); printf("links: pair %d\n", link("/tmp/pair1", "/tmp/pair2")); return 0; }
    if (argc > 1 && !strcmp(argv[1], "single")) {   // after the kernel prompt's own rm took /tmp/pair1
        struct stat st; int gone = stat("/tmp/pair1", &st), r = stat("/tmp/pair2", &st); printf("links: single %s\n", gone && !r && st.st_nlink == 1 && st.st_size == 1 && !unlink("/tmp/pair2") ? "right" : "WRONG"); return 0;
    }
    mkdir(top, 0777); mkdir(at("d"), 0777); mkdir(at("e"), 0777);
    if (argc > 3 && !strcmp(argv[1], "rand")) {
        unsigned long s = 88172645463325252ul ^ (strtoul(argv[2], 0, 10) * 2654435761ul), h = 1469598103934665603ul; long n = atol(argv[3]);
        const char *names[6] = { "d/a", "d/b", "d/c", "e/a", "e/b", "e/c" }; int held = -1;
        for (long i = 0; i < n; i++) {
            s ^= s << 13; s ^= s >> 7; s ^= s << 17; int x = (s >> 8) % 6, y = (s >> 16) % 6, what = (s >> 24) % 8; long r = 0;
            errno = 0;
            if (what == 0) { int f = open(at(names[x]), O_CREAT | O_WRONLY, 0644); r = f < 0 ? -errno : 1; if (f >= 0) { char c = 'A' + i % 26; pwrite(f, &c, 1, 0); close(f); } }
            else if (what == 1 || what == 2) r = link(at(names[x]), at(names[y])) ? -errno : 1;
            else if (what == 3) r = unlink(at(names[x])) ? -errno : 1;
            else if (what == 4) r = rename(at(names[x]), at(names[y])) ? -errno : 1;
            else if (what == 5) { if (held >= 0) { struct stat st; fstat(held, &st); r = st.st_nlink * 100 + st.st_size; close(held); held = -1; } else { held = open(at(names[x]), O_RDONLY); r = held < 0 ? -errno : 2; } }
            else if (what == 6) { char c = 'a' + i % 26; int f = open(at(names[x]), O_WRONLY); r = f < 0 ? -errno : 3; if (f >= 0) { pwrite(f, &c, 1, 1 + i % 3); close(f); } }
            else { char b[8] = ""; int f = open(at(names[x]), O_RDONLY); r = f < 0 ? -errno : read(f, b, 7); if (f >= 0) close(f); for (int j = 0; j < 7; j++) r = r * 31 + b[j]; }
            h = (h ^ (unsigned long)r) * 1099511628211ul;
            for (int j = 0; j < 6; j++) { struct stat st; long v = stat(at(names[j]), &st) ? -1 : (long)st.st_nlink * 1000 + st.st_size; h = (h ^ (unsigned long)v) * 1099511628211ul; }
            h = (h ^ (unsigned long)(listed("d", "a") + 2 * listed("d", "b") + 4 * listed("d", "c") + 8 * listed("e", "a") + 16 * listed("e", "b") + 32 * listed("e", "c"))) * 1099511628211ul;
        }
        for (int j = 0; j < 6; j++) unlink(at(names[j])); rmdir(at("d")); rmdir(at("e")); rmdir(top);
        printf("links: rand %s %ld %016lx\n", argv[2], n, h); return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "edges")) {   // BloodOS's own rules (docs/links.md), which Linux does not have
        // `links edges old`: on a keep drive in the first format, which cannot write a second name down, names stay
        // under /tmp and /dev/shm. Without a drive, or with one in the second format, they may be anywhere.
        int old = argc > 2 && !strcmp(argv[2], "old");
        int right = 0; put("d/f", "f"); symlink(at("d/f"), at("d/sym")); mkdir("/root/linkroom", 0755);
        if (old) {
            right += link(at("d/f"), "/root/linkroom/x") == -1 && errno == EPERM;                                  // a name outside /tmp and /dev/shm
            right += link(at("d/f"), at("d/g")) == 0 && rename(at("d/g"), "/root/linkroom/g") == -1 && errno == EXDEV;   // a file with two names stays
            right += rename(at("d"), "/root/linkroom/d") == -1 && errno == EXDEV;                                    // and so does the folder holding it
        } else {
            struct stat a, b;
            right += link(at("d/f"), "/root/linkroom/x") == 0 && !stat(at("d/f"), &a) && !stat("/root/linkroom/x", &b) && a.st_ino == b.st_ino && b.st_nlink == 2;
            right += link(at("d/f"), at("d/g")) == 0 && rename(at("d/g"), "/root/linkroom/g") == 0 && !stat("/root/linkroom/g", &b) && a.st_ino == b.st_ino && b.st_nlink == 3;
            right += rename(at("d"), "/root/linkroom/d") == 0 && !stat("/root/linkroom/d/f", &b) && a.st_ino == b.st_ino && rename("/root/linkroom/d", at("d")) == 0;
            unlink("/root/linkroom/x"); rename("/root/linkroom/g", at("d/g"));
        }
        {   // A second name for a symbolic link is a name of the link itself, as on Linux; linkat follows it when asked to.
            // Only its owner may give it one: a link's own mode is open to all and says nothing.
            struct stat l1, l2, f1, f3; char to[200]; long n;
            int own = link(at("d/sym"), at("d/s2")) == 0 && !lstat(at("d/sym"), &l1) && !lstat(at("d/s2"), &l2) && l1.st_ino == l2.st_ino && l2.st_nlink == 2 && S_ISLNK(l2.st_mode)
                      && (n = readlink(at("d/s2"), to, sizeof to - 1)) > 0 && (to[n] = 0, !strcmp(to, at("d/f"))) && holds("d/s2", "f");
            int through = linkat(AT_FDCWD, at("d/sym"), AT_FDCWD, at("d/s3"), AT_SYMLINK_FOLLOW) == 0 && !stat(at("d/f"), &f1) && !lstat(at("d/s3"), &f3) && f1.st_ino == f3.st_ino && S_ISREG(f3.st_mode);
            chmod(top, 0777); chmod(at("d"), 0777); fflush(stdout); pid_t who = fork(); if (who == 0) { setgid(1000); setuid(1000); _exit(link(at("d/sym"), at("d/stolen")) == -1 && errno == EPERM); }
            int how; waitpid(who, &how, 0); chmod(at("d"), 0755);
            // A link to itself leads nowhere, and nothing is made there; a path may go through forty links and no more.
            char c[300], nm[32], was[300]; int chain = 0; unlink(at("d/self")); int nowhere = symlink("self", at("d/self")) == 0 && open(at("d/self"), O_CREAT | O_WRONLY, 0644) == -1 && stat(at("d/self"), &f1) == -1 && mkdir(at("d/self/x"), 0755) == -1 && unlink(at("d/self")) == 0;
            strcpy(was, "f"); for (int i = 0; i < 41; i++) { snprintf(nm, sizeof nm, "d/c%d", i); snprintf(c, sizeof c, "%s", at(nm)); symlink(was, c); chain += stat(c, &f1) == 0; snprintf(was, sizeof was, "c%d", i); }
            for (int i = 0; i < 41; i++) { snprintf(nm, sizeof nm, "d/c%d", i); unlink(at(nm)); }
            right += nowhere && chain == 40 && own && through && WEXITSTATUS(how) == 1 && unlink(at("d/s2")) == 0 && unlink(at("d/s3")) == 0 && !lstat(at("d/sym"), &l1) && l1.st_nlink == 1;
        }
        int many = 0; char nm[32]; for (; many < 2000; many++) { snprintf(nm, sizeof nm, "e/m%d", many); if (link(at("d/f"), at(nm))) break; }
        right += many == 999 && errno == EMLINK;                                                                  // a thousand names and no more (one is d/g)
        chmod(at("e"), 0700); fflush(stdout); pid_t k = fork(); if (k == 0) { setgid(1000); setuid(1000); _exit(link(at("e/m1"), "/tmp/stolen") == -1 && errno == EACCES); }
        int st; waitpid(k, &st, 0); right += WEXITSTATUS(st) == 1;                                                // not through a folder one may not enter
        for (int i = 0; i < many; i++) { snprintf(nm, sizeof nm, "e/m%d", i); unlink(at(nm)); }
        unlink(at("d/g")); unlink(at("d/sym")); unlink(at("d/f")); rmdir(at("d")); rmdir(at("e")); rmdir(top); rmdir("/root/linkroom");
        printf("links: edges %s%d of 6 right\n", old ? "old " : "", right); return right != 6;
    }
    put("d/one", "first");
    check("a second name", link(at("d/one"), at("e/two")) == 0 && nlink("d/one") == 2 && nlink("e/two") == 2 && holds("e/two", "first"));
    struct stat a, b; stat(at("d/one"), &a); stat(at("e/two"), &b);
    check("both names are the same file", a.st_ino == b.st_ino && listed("d", "one") == 1 && listed("e", "two") == 1);
    check("a folder tells the file's number for both names", number("d", "one") == (long)a.st_ino && number("e", "two") == (long)a.st_ino);
    check("a name with a slash at its end", link(at("d/one"), at("e/new/")) == -1 && errno == ENOENT);
    put("e/two", "second"); check("written through one name, read through the other", holds("d/one", "second"));
    check("the name is taken", link(at("d/one"), at("e/two")) == -1 && errno == EEXIST);
    check("no name for what is not there", link(at("d/none"), at("e/x")) == -1 && errno == ENOENT);
    check("no second name for a folder", link(at("d"), at("e/folder")) == -1 && errno == EPERM);
    check("moving one name onto the other does nothing", rename(at("d/one"), at("e/two")) == 0 && nlink("d/one") == 2 && nlink("e/two") == 2);
    check("a name can move", rename(at("e/two"), at("d/three")) == 0 && nlink("d/three") == 2 && listed("e", "two") == 0 && listed("d", "three") == 1 && holds("d/three", "second"));
    int f = open(at("d/one"), O_RDWR);
    check("the first name goes, the file stays under the other", unlink(at("d/one")) == 0 && nlink("d/three") == 1 && holds("d/three", "second") && listed("d", "one") == 0);
    check("the last name goes, the open file stays", unlink(at("d/three")) == 0 && fstat(f, &a) == 0 && a.st_nlink == 0 && pread(f, top + 40, 6, 0) == 6 && listed("d", "three") == 0);
    close(f);
    put("d/p", "p"); put("d/q", "q"); link(at("d/p"), at("d/p2"));
    check("moving a file onto one name of another takes only that name", rename(at("d/q"), at("d/p2")) == 0 && holds("d/p2", "q") && holds("d/p", "p") && nlink("d/p") == 1);
    link(at("d/p"), at("e/p3")); check("a folder moves with the names in it", rename(at("e"), at("d/inner")) == 0 && holds("d/inner/p3", "p") && nlink("d/inner/p3") == 2 && unlink(at("d/p")) == 0 && holds("d/inner/p3", "p"));
    int many = 0; char nm[32]; for (; many < 400; many++) { snprintf(nm, sizeof nm, "d/m%d", many); if (link(at("d/inner/p3"), at(nm))) break; }
    check("400 names for one file", many == 400 && nlink("d/inner/p3") == 401);
    for (int i = 0; i < many; i++) { snprintf(nm, sizeof nm, "d/m%d", i); unlink(at(nm)); }
    check("and gone again", nlink("d/inner/p3") == 1);
    // somebody else's file: a name for it only if they could read and write it
    put("d/secret", "s"); chmod(at("d/secret"), 0600); put("d/open", "o"); chmod(at("d/open"), 0666); chmod(at("d"), 0777);
    fflush(stdout); pid_t k = fork(); if (k == 0) { setgid(1000); setuid(1000); int no = link(at("d/secret"), at("d/mine")) == -1 && errno == EPERM, yes = link(at("d/open"), at("d/mine2")) == 0; _exit(no + 2 * yes); }
    int st; waitpid(k, &st, 0); check("a user gets no name for a file they may not read and write, and one for a file they may", WEXITSTATUS(st) == 3);
    unlink(at("d/mine2")); unlink(at("d/secret")); unlink(at("d/open")); unlink(at("d/p2")); unlink(at("d/inner/p3")); rmdir(at("d/inner")); rmdir(at("d")); rmdir(top);
    printf("links: %d/%d passed\n", passed, total); return passed != total;
}
