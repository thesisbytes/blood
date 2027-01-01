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

Hard links for plain files, where both names are under `/tmp` or `/dev/shm`. Anywhere else `link()` says EPERM.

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
- Differs from Linux: a second name for a symbolic link is refused (Linux links the link itself).

Tested with `programs/links.c`: 17 fixed checks and a random test (three names in two folders, every answer and every
`st_nlink`, size and listing folded into one number) that gives Linux's number for the same seed, and `links edges`
for the rules above that Linux does not have. Python's `multiprocessing.Queue` and `Pool` work.

## Still to do

The keep drive (point 5): a round of its own, with power cuts.
