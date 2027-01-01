# Hard links: what they take

Not built. Central asked for hard links so that Python's `multiprocessing` works (`sem_open` makes its file under a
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

## Until then

`link()` says EPERM, as it did. Python's `multiprocessing.Queue` and `Pool` do not work; `threading`, `subprocess`
and `os.fork` do.
