# Hard links: what they take

The first step is built (see "As built" at the end); the keep drive is not. Central asked for hard links so that Python's `multiprocessing` works (`sem_open` makes its file under a
passing name in `/dev/shm`, links it to the real name, and removes the passing one), and said: if that is too much
for one round, write down what it takes and do `/dev/shm` first. `/dev/shm` is there now. This page is the rest.

## Why it is not small

A file here has exactly one name. A `Node` holds its own `path`; the index maps that path to the node; a folder's
list holds node numbers, and a listing prints each node's own name. A hard link is a second name for the same node,
and each of those three places assumes there is one.

## What has to change

1. **Names apart from files.** A folder's list must hold entries (a name and a node), not nodes. The index already
   maps any path to a node, so opening, stat and everything by path works for a second name as soon as it is in the
   index; it is listings, removal and moves that need the entry.
2. **A count on the node** (`nlink`), shown by `stat`. `unlink` takes away one name; the node goes when the last
   name has gone and nobody has it open, as today.
3. **`Node.path` loses its meaning** as "the" name. It is used for `/proc/PID/fd`, for `getcwd`, for the folder an
   open folder lists, for `kept()` (is this under `/tmp`?), and by both keep formats. Each use needs a decision:
   any one name will do for most; `kept()` must say yes if any name is outside `/tmp`.
4. **rename** of one name onto another name of the same file does nothing (that is the rule); moving a folder must
   move every name inside it, not every node.
5. **Both keep formats** store one record per file with one path. A second name needs a record that says "the same
   file as that one", and loading must make the file once. In format 2 the two records would name the same blocks,
   which its check forbids today ("no block named twice"), so the check must know links. A power cut between making
   the link and removing the old name must leave a file with two names, one name, or the old name, never none.
6. **Who may**: Linux refuses a link to a file the caller could not read and write, and to a folder. So here.

## What I would do first

Entries in folders (1) and the count (2), for files in folders that are never kept (`/tmp`, `/dev/shm`), where (5)
does not arise. That is enough for `sem_open`, and it can be tested against Linux with a program like `locks`. The
keep formats after that, as a round of their own with power cuts.

## As built: the first step

Hard links for plain files, where both names are under `/tmp` or `/dev/shm`. Anywhere else `link()` said EPERM.
(Since "The keep drive: as built" below, that limit and the EXDEV rule hold only with a keep drive in the first format.)

- **How.** A file's node keeps one name. Every further name is a small node of its own, a name node, that stands in
  the folder's list and says which file it is a name of. The index maps every name to the file itself, so opening,
  stat and everything else by path needed no change. Folders' lists, listings and moving a folder work on nodes as
  before, and a name node is a node.
- **The count** is in `stat` (`st_nlink`), 0 for an open file whose last name is gone.
- **unlink** takes one name. If it is the one the file calls itself by, another name takes that place, so
  `/proc/PID/fd` never shows a name that is gone while another exists.
- **rename** of one name onto another name of the same file does nothing. A name can move; a folder moves with the
  names in it. Moving a file onto one name of another file takes only that name from the other.
- **Central's rules**: a file with more than one name, or a folder holding one, does not move out to where files are
  kept (EXDEV, so `mv` copies). A name costs what an empty file costs and counts against the room for names.
- **Who may**: root, the file's owner, or someone who may read and write it; and they must be able to write the
  folder of the new name and get through the folders on the way. Not a folder, not a link, not a socket.
- **At most 1,000 further names for one file** (EMLINK), so that looking through a file's names stays cheap.
- **A symbolic link** can have a second name too, as on Linux: `link()` names the link itself and does not follow it;
  `linkat` with AT_SYMLINK_FOLLOW names what it points to. Only the link's owner (or root) may: a link's mode is open
  to all and says nothing. On the keep drive it is a name record like any other, but the first save that holds one
  sets feature bit 1 in the superblock, so that a kernel which knows names for plain files only (one day of
  kernels, `48a99e9` to `642b04e`) refuses the drive instead of calling the save damaged. Tried with `642b04e`.
- **A path goes through forty links and no more**, as on Linux; a link to itself leads nowhere (ENOENT here, ELOOP on Linux)
  and nothing can be made through it. `links sym` mixes links, files and names at random; Linux gives the same number.

Tested with `programs/links.c`: 17 fixed checks and a random test (three names in two folders, every answer and every
`st_nlink`, size and listing folded into one number) that gives Linux's number for the same seed, and `links edges`
for the rules above that Linux does not have. Python's `multiprocessing.Queue` and `Pool` work.

## The keep drive: as built

Central took the design apart (six holes, all closed below) and answered its two questions. This is what the code does.

**Only format 2.** A drive in the first format has no place to write a second name down. With such a drive, names
stay under `/tmp` and `/dev/shm` as before (EPERM elsewhere, EXDEV for moving a file with several names out of
there), and `keep` says so in a line of its own. A failed `link()` offers nothing. With a format 2 drive, a blank
one, or none, a name may be anywhere, and the EXDEV rule is gone.

**On the drive.** A file is saved once, under one of its names. Each further name in a kept folder is one more
record at the end of the table, a *name record*: kind 0x1000, its path the name, and where a link's target would
stand, the name the file was saved under. No size, no blocks. A name under `/tmp` or `/dev/shm` is not saved; a
file whose every name is there is not saved.

**Which name a file is saved under**: the one its node carries, if that is in a kept folder; else the first of its
other names that is. A file made under `/tmp` and then named under `/root` is saved under the `/root` name.
The bytes on the drive go by the file, not by the name: when the name a file was saved under is removed, the next
save writes a table and nothing else (1 MB file, name removed: 4 KB written).

**A file of the disk image.** Such a file is not saved until it changes. `link()` on one makes it a file of its
own that is kept, whole, as the first write to it would: the name record needs something on the drive to name. It
costs the file's size once, in memory and on the drive. This happens for a name under `/tmp` too, because that
name can be moved to a kept folder afterwards.

**Loading.** Files and folders first, as before, then the name records, each made with the `disk_link` that
`link()` uses.
- *The disk image has something at the name's path* (its own file was removed and the name given to another, or a
  newer image brings a new file there): the name record takes the path, as a file record would. A folder there
  cannot be replaced; the drive is then not saved to, and that is said.
- *Its file was left out* because its bytes on the drive are damaged: the name is left out with it, and counted in
  what is told ("1 file ... left out: /root/lk/a (and 3 other names of the same)"). Nothing is saved until
  `keep accept`, so file and names stay on the drive until then.
- *No room for the name* (memory, or more than 1,000 names): "not every kept file fits in memory", nothing saved.
- These make a table *damaged*, and the save before is used: a name record on a drive whose superblock does not
  allow them; one with a size, blocks or no target; any other record after the first name record; two records
  with one path; a name whose target is not a plain file in an earlier record. Comparing every path with every
  other takes memory, so it is done for tables of up to as many records as this machine could load at all; a
  longer one is "does not fit", not damage.

**A power cut between two names.** A save is the whole tree as it was between two system calls. A program that
links a new name and then removes the old one is saved with the old name, with both, or with the new one; never
with none.

**An older kernel.** A kernel that knows format 2 but not name records would call such a table damaged, fall back
to the save before, and write its next save over the newer one. So the first save that holds a name record
rewrites the superblock as `BLODKEP3`: one sector, in place, after the files and the table are durable, flushed,
and before the root is written. If that write fails, no root follows. A kernel from before says "this is not a
BloodOS keep drive" and writes nothing (tried with the kernel of `808ed94`: the drive is the same byte for byte
afterwards). A cut just after the superblock leaves a `BLODKEP3` drive whose newest save has no names, which
reads as format 2 does. The magic never goes back, and a drive without names never gets it.

**The last change of magic.** The `BLODKEP3` superblock carries a word of feature bits under its checksum (bit 0:
name records; bit 1: a name record may name a symbolic link). A kernel refuses a drive with a bit it does not know ("written by a newer BloodOS"), and writes
nothing to it. Whatever comes next is a bit, not a magic.

**The first format meets links anyway** in one way: names are made on a format 2 drive or without one, and then
`keep format old` (or the test switch `keepfmt=1`) makes the drive a first-format one. A save there is refused
with the reason (`sync` says "NOT saved", `keep` says why), until the extra names are gone; it is never saved as
two files or with a name missing. `keep upgrade` is refused in that state too, since its first step is a save
in the old format.

**Tests** (`test.py`, KEEP2): names after a restart (three names of one file, a file made under `/tmp`, a file of
the image, a name the image has for another file); the saved name removed; a power cut at every write of the first
save with names and of the save that drops a name; ten hostile name records; the three superblock cases; a
damaged file with four names; the first format's two cases; and the model with link and unlink among its steps
and some names under `/tmp` (`model lrun`, `model lcheck`).

**Not tested**: no room for a name while loading. It needs a made-up drive with more names than fit.
