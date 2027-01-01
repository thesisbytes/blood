// A model of a folder of files, for the keep drive: `model run SEED` changes files one system call at a time, in an
// order that follows from the seed alone, and syncs now and then. `model check SEED` looks at what is in the folder
// and replays the same steps in memory to find the step whose result it is. After a power cut the files must be
// exactly as they were after some step, and not an earlier one than the last sync that was reported.
//   model run SEED       change files for ever; prints "model: synced STEP" after each sync
//   model check SEED     prints "model: state of step LOW to HIGH" or "model: NO STEP MATCHES"
//   model lrun SEED, model lcheck SEED    the same, and a step may also give a file a second name (link) or take one
//                        name away. Every fourth file has its second name under /tmp, where nothing is kept: after a
//                        restart that name must be gone, and the file with it if it had no other.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#define FILES 16
#define MOST 40000
static const char *dir = "/root/model", *tmp = "/tmp/model";
// `names`: bit 0 its x name is there, bit 1 its y name. `other`: the name it is reached by, if it has that one.
struct file { int names, other; long len; unsigned char *b; unsigned long sum; };
static struct file sim[FILES], real[FILES];
static int links;
static unsigned long rnd_state;
static unsigned long rnd(void) { rnd_state ^= rnd_state << 13; rnd_state ^= rnd_state >> 7; rnd_state ^= rnd_state << 17; return rnd_state; }
static unsigned long sum_of(const unsigned char *b, long n) { unsigned long h = 1469598103934665603ul; for (long i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ul; return h ^ n; }
static int lost(int j, int other) { return links && other && j % 4 == 3; }     // a name that does not outlive a restart
static void name_of(char *out, int j, int other) { sprintf(out, "%s/%c%d", lost(j, other) ? tmp : dir, other ? 'y' : 'x', j); }
// One step: decides what to do from the random numbers, does it in memory, and for real if `live`.
static void step(int live) {
    unsigned long r = rnd(); int j = r % FILES, what = (r >> 8) % (links ? 13 : 10); struct file *f = &sim[j]; char name[64], to[64];
    long off = (r >> 16) % 30000, len = 1 + (r >> 32) % 9000; unsigned char fill = r >> 48;
    if (f->names && !(f->names >> f->other & 1)) f->other = !f->other;
    name_of(name, j, f->other); name_of(to, j, !f->other);
    if (what < 2) {            // make it, if it is not there
        if (!f->names) { f->names = 1 << f->other; f->len = 0; f->sum = sum_of(f->b, 0); }
        if (live) { int d = open(name, O_CREAT | O_WRONLY, 0644); if (d >= 0) close(d); }
    } else if (what < 7) {     // write a piece
        if (!f->names) return;
        if (off > f->len) memset(f->b + f->len, 0, off - f->len);
        for (long i = 0; i < len; i++) f->b[off + i] = fill + i;
        if (off + len > f->len) f->len = off + len;
        f->sum = sum_of(f->b, f->len);
        if (live) { int d = open(name, O_WRONLY); if (d >= 0) { if (pwrite(d, f->b + off, len, off) != len) { puts("model: short write"); exit(1); } close(d); } }
    } else if (what == 7) {    // cut it short, or make it longer with nothing
        if (!f->names) return;
        if (off > f->len) memset(f->b + f->len, 0, off - f->len);
        f->len = off; f->sum = sum_of(f->b, f->len);
        if (live) truncate(name, off);
    } else if (what == 8) {    // give it its other name. With both names already, rename does nothing, by the rules.
        if (!f->names) return;
        if (live && rename(name, to)) { printf("model: rename %s %s failed\n", name, to); exit(1); }
        if (f->names != 3) { f->other = !f->other; f->names = 1 << f->other; }
    } else if (what == 9) {    // take the name away; the file goes with its last
        if (!f->names) return;
        f->names &= ~(1 << f->other);
        if (live && unlink(name)) { printf("model: unlink %s failed\n", name); exit(1); }
    } else {                   // a second name for it
        if (f->names == 0 || f->names == 3) return;
        f->names = 3;
        if (live && link(name, to)) { printf("model: link %s %s failed\n", name, to); perror("link"); exit(1); }
    }
}
int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    if (argc < 3) { puts("usage: model run SEED | model check SEED | model lrun SEED | model lcheck SEED"); return 2; }
    links = argv[1][0] == 'l';
    const char *cmd = argv[1] + links;
    rnd_state = 88172645463325252ul ^ (strtoul(argv[2], 0, 10) * 2654435761ul);
    for (int j = 0; j < FILES; j++) { sim[j].b = calloc(1, MOST); real[j].b = calloc(1, MOST); }
    if (!strcmp(cmd, "run")) {
        mkdir(dir, 0755); mkdir(tmp, 0755);
        for (long s = 1;; s++) {
            step(1);
            if (s % 11 == 0) { int d = open(dir, O_RDONLY); int e = fsync(d); close(d); if (e) { printf("model: sync failed at step %ld\n", s); return 1; } printf("model: synced %ld\n", s); usleep(3000); }   // no faster
        }
    }
    // What is there now. Anything else in the folder is no state the steps can make.
    for (int j = 0; j < FILES; j++) for (int o = 0; o < 2; o++) {
        char name[64]; struct stat st, first; name_of(name, j, o); int d = open(name, O_RDONLY); if (d < 0) continue;
        fstat(d, &st);
        if (real[j].names) {   // both names: they must be one file
            name_of(name, j, 0); stat(name, &first);
            if (first.st_ino != st.st_ino || st.st_nlink != 2) { printf("model: NO STEP MATCHES: file %d has two names that are not one file (%ld links)\n", j, (long)st.st_nlink); return 1; }
        } else if (st.st_nlink > 2) { printf("model: NO STEP MATCHES: file %d has %ld names\n", j, (long)st.st_nlink); return 1; }
        real[j].names |= 1 << o; real[j].len = read(d, real[j].b, MOST); close(d);
        if (real[j].len < 0) real[j].len = 0;
        real[j].sum = sum_of(real[j].b, real[j].len);
    }
    for (int j = 0; j < FILES; j++) {
        char name[64]; struct stat st; name_of(name, j, real[j].names == 2);
        if (real[j].names && real[j].names != 3 && (stat(name, &st) || st.st_nlink != 1)) { printf("model: NO STEP MATCHES: file %d has one name and %ld links\n", j, (long)st.st_nlink); return 1; }
    }
    long low = -1, high = -1, most = argc > 3 ? atol(argv[3]) : 200000;
    for (long s = 0; s <= most; s++) {
        if (s) step(0);
        int same = 1;
        for (int j = 0; j < FILES && same; j++) {
            int names = sim[j].names & (lost(j, 1) ? 1 : 3);    // what a restart leaves of it
            same = names == real[j].names && (!names || (sim[j].len == real[j].len && sim[j].sum == real[j].sum));
        }
        if (same) { if (low < 0) low = s; high = s; }
    }
    if (high < 0) { puts("model: NO STEP MATCHES"); return 1; }
    printf("model: state of step %ld to %ld\n", low, high); return 0;
}
