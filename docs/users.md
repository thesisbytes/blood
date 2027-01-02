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
  - The new user gets the first number from 1000 that no user or group has, **that owns no file and runs no program**: a
    removed user's files and programs must not become the next user's. A group of the same name and number. A folder
    `/home/NAME` that is the user's alone (`drwxr-x---`).
  - If `/home/NAME` is there already and its owner's number has no name any more, this is that user, removed before: it
    gets its number back, and the folder stays as it is. If the folder is somebody else's or root's, the folder becomes
    the user's; what is in it stays whose it was.
  - `deluser` takes the user's line and the group of the same name and number. The folder and the files stay, as the
    number's. What the user runs, runs on. `root`, `sshd` and `nobody` cannot be removed.
  - Both write the whole file anew from what a reader would be shown (below), so they also tidy a file that had bad
    lines in it. At most 64 KB: a longer file is not touched by either, since what lies behind would be lost.
  - A file that came with the disk image is copied before it is changed. The image stays as it is.
- **A service** may run as any user the file has (`user NAME` in `/etc/services`), with that user's group and, for a made user, its home in `HOME`.

## A broken file keeps nobody out

`root`, `sshd` and `nobody` are the kernel's own. Whoever opens `/etc/passwd` to **read** it is shown:
1. those three lines, exactly as the kernel writes them, whatever the file says about them;
2. then every line of the file that is well made (seven fields, a proper name: letters, digits, `-`, `_`, `.`, which is more than `adduser` makes, numbers that fit, a home that
   begins with `/`), is not about one of the three, is not a second line for a name, and **is not user 0**.

If the file is exactly that already, the reader gets the file itself. If not (emptied, full of noise, a second
root, a line for `root` with another shell, a name with a colon in it, 13 MB long), the reader gets that text
instead, made on the spot from the first 64 KB. `/etc/group` the same, with `root` as the kernel's own line and no
second group 0. A file that is not there at all reads as the three lines, as before, and so
does a link or a folder in its place, wherever the link leads: a link to nowhere would keep root out.

So sshd always finds its `sshd` user and `root` can always sign in, with `/root` and `/bin/bash`, and put the file
right. What follows from it, and is meant:
- root's shell and home cannot be changed through the file.
- There is one name for user 0. A line `toor:x:0:0:...` is in the file if root writes it, and no program sees it.
- Writers get the real file. But an editor reads before it writes, so it shows what every reader is shown, and saving
  from it drops the bad lines. `tail -c +1 <> /etc/passwd` shows the file as it is.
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

`programs/who.c`. In LINUX: add, remove, the number that is not given twice, twenty tries as a user, and nine ways
of breaking the file (a second root, bad names, noise, no root, 13 MB, gone), after each of which a reader finds the
three as they must be. In KEEP2: a user after a restart, a second root and the 13 MB file on the drive, and the plug
pulled three times while the file is replaced again and again. On the big disk: `adduser` from bash, `id`, `su`,
`whoami`, and the new user kept out of `/etc`; signed in over ssh with a key of its own, and root signed in while
`/etc/passwd` is a link to nowhere. USERS2: the file from the disk image, and the image as it was after a trap.

## Groups that count

A line `house:x:1100:ann,bob` in `/etc/group` used to be shown by `id` and open nothing: a process had one group.

- **A process has further groups**, 1,024 at most (`su` refuses a user who is in more than the kernel takes, so the limit is high): `setgroups` (root only) sets them, `getgroups` tells them, `fork`
  and `exec` keep them, `Groups:` in `/proc/PID/status` shows them. They count wherever its own group does: reading,
  writing and entering by a file's group bits, and a terminal's.
- **Who gets them**: whoever signs a user in sets them from `/etc/group`. `su` and sshd do that themselves (they
  call `setgroups`); a service with `user NAME` gets them from the kernel at its start. A running program keeps what
  it has: being put into a group, or taken out, counts from the next sign-in.
- **Nobody gets into a group by their own doing.** `setgroups` is root's. A process that gives up being root keeps
  the list it had, as on Linux, so whoever drops root sets the list first; root itself has none. A line for group 0
  is never shown, so the file puts nobody into root's group.
- **`chown`**: a file's owner may give it to a group the owner is in, or to the one it has, and nothing else. A file that
  changes hands loses its set-user bit, and its set-group bit if its group may run it, whoever does it. In a folder one may
  not enter the answer is the same for a name that is there and one that is not.
- **The set-group bit on a folder** (`chmod 2770`) gives the folder's group to what is made in it, and the bit to
  folders made in it. That is what keeps a shared folder shared. `mkdir` itself never sets it from the mode it is given, as on Linux. The bit can only be set by somebody who is in
  the file's group (or root): for anyone else `chmod` leaves it out, silently, as on Linux; and a file a group may run, made in such a
  folder by somebody outside the group, cannot carry it.
- **`addgroup NAME`, `delgroup NAME`, `adduser NAME GROUP`, `deluser NAME GROUP`**, at the prompt and from a shell.
  A group gets the first number from 1000 that is nobody's, as a user does. A user's own group stays while the user
  does. `deluser NAME` takes the name out of every group, so a user made again does not find them waiting. A
  number is somebody's as long as a running program is in that group, also after `delgroup`. A group's line may be as
  long as the file (64 KB): a line that is not shown would be lost at the next change.

Tests: `programs/owners.c` does random chowns, chmods, mkdirs and opens as six users in changing groups, and prints
Linux's numbers. `programs/grp.c`: `grp share` is the whole story with three users, one of them outside the group; GROUPS in
the suite runs it with every refusal of the four commands; KEEP2 has the shared folder after a restart; on the big
disk `su` gives two users their groups and the note one wrote is read by the other only once it is in the group.

## Not done

- No passwords (`/etc/shadow`): a user is become with `su` by root, or signed in to over ssh with a key in
  `/home/NAME/.ssh/authorized_keys` (the folder and the file must be the user's own, or sshd does not take them).
- No `addgroup`, and no supplementary groups: a process has one group. `setgroups` says 0 and changes nothing.
