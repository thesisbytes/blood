# Users that exist

Asked for by Central: two programs live in a BloodOS as users 1001 and 1002, and the system knew them only as
numbers, because `/etc/passwd` and `/etc/group` were fixed texts the kernel made up.

## What there is now

- **Both are real files** once somebody writes them: root's, for all to read (`-rw-r--r--`), kept by the keep drive
  like any file. Until then they are not files at all and read as the text the kernel used to make up (`root`,
  `sshd`, `nobody`; group `root`), so a machine nobody added a user to keeps nothing about users on its drive, and a
  drive from before needs nothing done to it. The first `adduser`, or the first opening for writing by root (an
  editor, `echo >> /etc/passwd`), makes the file with those lines in it.
- **`adduser NAME`** and **`deluser NAME`**, for root, at the `blood>` prompt and from a shell (`/bin/adduser` and
  `/bin/deluser` ask the kernel through `/proc/services`, as `service` does).
  - A name is small letters, digits, `-` and `_`, begins with a letter or `_`, and is 32 long at most. So no colon,
    no newline, nothing a line of the file could be broken with.
  - The new user gets the next number from 1000 that no user or group has **and that owns no file**: a removed
    user's files must not become the next user's. A group of the same name and number. A folder `/home/NAME` that
    is the user's alone (`drwxr-x---`). If a folder of that name is there already it becomes the user's; what is in
    it stays whose it was.
  - `deluser` takes the user's line and the group of the same name and number. The folder and the files stay, as the
    number's. What the user runs, runs on. `root`, `sshd` and `nobody` cannot be removed.
  - Both write the whole file anew from what a reader would be shown (below), so they also tidy a file that had bad
    lines in it. At most 64 KB: after that `adduser` says the file is full.
- **A service** may run as any user the file has (`user NAME` in `/etc/services`), with that user's group.

## A broken file keeps nobody out

`root`, `sshd` and `nobody` are the kernel's own. Whoever opens `/etc/passwd` to **read** it is shown:
1. those three lines, exactly as the kernel writes them, whatever the file says about them;
2. then every line of the file that is well made (seven fields, a proper name, numbers that fit, a home that
   begins with `/`), is not about one of the three, is not a second line for a name, and **is not user 0**.

If the file is exactly that already, the reader gets the file itself. If not (emptied, full of noise, a second
root, a line for `root` with another shell, a name with a colon in it, 13 MB long), the reader gets that text
instead, made on the spot from the first 64 KB. `/etc/group` the same, with `root` as the kernel's own line and no
second group 0. A file that is not there at all reads as the three lines, as before.

So sshd always finds its `sshd` user and `root` can always sign in, with `/root` and `/bin/bash`, and put the file
right. What follows from it, and is meant:
- root's shell and home cannot be changed through the file.
- There is one name for user 0. A line `toor:x:0:0:...` is in the file if root writes it, and no program sees it.
- Writers get the real file: an editor opens what is there, also the bad lines, and saves what it likes.
- Inside a folder a process is shut into (chroot) none of this applies: `/etc/passwd` there is an ordinary file.

## Who may change them

Only root: the files are root's and `/etc` is root's. A user cannot write them, cut them, rename anything over them
or them away, remove them, make a file or a link in `/etc`, or give them a second name in a folder of its own (a
second name needs the right to write the file). `who as NAME` in the tests tries twenty such things as a user
made with `adduser`.

## The keep drive

The files are files: a change is on the drive with the next save, whole or not at all. A tool that writes a new
file and renames it over the old one is saved with the old one or the new one. A drive with a broken file on it
loads like any drive; what is shown to readers is decided at each open, not at the start.

## Tests

`programs/who.c`. In LINUX: add, remove, the number that is not given twice, twenty tries as a user, and six ways
of breaking the file (a second root, bad names, noise, no root, 13 MB, gone), after each of which a reader finds the
three as they must be. In KEEP2: a user after a restart, a second root and the 13 MB file on the drive, and the plug
pulled three times while the file is replaced again and again. On the big disk: `adduser` from bash, `id`, `su`,
`whoami`, and the new user kept out of `/etc`.

## Not done

- No passwords (`/etc/shadow`): a user is become with `su` by root, or signed in to over ssh with a key, which needs
  `/home/NAME/.ssh/authorized_keys` and is not tried here.
- No `addgroup`, and no supplementary groups: a process has one group.
- A service with `user NAME` for a made user: the line is read through the same lookup, but no test starts one.
