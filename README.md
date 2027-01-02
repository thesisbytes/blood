# BloodOS

**Moved to https://github.com/thesisbytes/bloodos.** This branch is how it was on 2027-01-02 and does not change any more.

A small x86-64 kernel written in Blood. It boots from USB on BIOS and UEFI PCs, and it runs unmodified
Linux programs, including the real Claude Code binary, up to its sign-in screen. In QEMU it has a network.

| File | What it is |
| --- | --- |
| `kernel.blood` | The OS: screen, keyboard, shell |
| `linux.blood` | Runs Linux programs: loader, memory, threads, system calls |
| `fs.blood` | Files, all in memory |
| `keep.blood` | The keep drive: saves written files to a second disk, and brings them back |
| `events.blood` | Pipes, socket pairs, eventfd, timers, epoll, and the socket calls |
| `signals.blood` | Signal handlers, masks, delivery and return |
| `procs.blood` | Processes: fork, exec, wait, address spaces, process groups |
| `pty.blood` | Virtual terminals (/dev/ptmx, /dev/pts/N) with line editing, echo and signals |
| `unix.blood` | Named local sockets: bind, listen, accept, connect, and passing open files |
| `users.blood` | Users and groups per process, file owners, permission checks, chroot |
| `net.blood` | Network: virtio-net driver, ARP, IPv4, UDP, TCP |
| `clot.c` | Tiny libc for Blood's runtime, plus hardware hooks |
| `boot.S`, `linker.ld` | From the bootloader to 64-bit mode, and in and out of programs |
| `build.sh` | Builds `build/bloodos.bin` and `build/bloodos.iso` |
| `mkdisk.sh`, `mkimage.py` | Build `disk.img`, the Linux programs BloodOS can run |
| `programs/` | Small Linux test programs: `hostile` tries to break the kernel, `files` tests the file system |
| `test.py`, `run.py` | Boot it in QEMU and test it, or type commands at it |
| `upgrade.sh` | Moves to a newer Blood release, only if the tests pass |
| `remote/` | tmux tabs over SSH, with BloodOS in one |
| `BLOOD_VERSION` | The Blood release in use |

## Run it in tmux on a remote Linux machine

    ./remote/setup.sh       # optional: SSH logins land in tmux tabs (Claude, Codex, BloodOS, shell)
    ./mkdisk.sh             # optional: disk.img with busybox and Claude Code for BloodOS

Skip `setup.sh` if you already have your own tmux setup: it adds a hook to your shell startup that takes
over SSH logins. `./remote/blood-vm` alone runs BloodOS in any terminal.

The `blood` tab runs BloodOS in QEMU and boots the newest build and `disk.img`. Try `programs`,
`claude --version`, `claude --help`, `sh`, `ls -la /bin`, `threads`. `trace PROGRAM` shows every system
call a program makes. Undo the tmux setup with `./remote/setup.sh --undo`.

## What Linux programs can do so far

Works: static and dynamically linked programs, threads, the keyboard, files and folders (create, write,
truncate, rename, delete, symbolic links), pipes, socket pairs, eventfd, timerfd, epoll and poll, outgoing
TCP and UDP sockets, name lookups, signals (handlers with full context, masks, alternate stacks, pausing
another thread), clocks and sleeping. `NAME=value PROGRAM` sets a variable.
A program that crashes is stopped and the shell carries on.

Programs can start other programs: fork, vfork, clone and posix_spawn, execve (also `#!` scripts), wait4,
pipes between them, SIGCHLD and SIGPIPE, kill by process or group, process groups and sessions,
close-on-exec, shared anonymous memory (up to 64 MiB per mapping, futexes in it work across processes),
select, waitid, alarm and setitimer (real time only). So `bash` pipelines and
`git init/add/commit/log` work, when `mkdisk.sh` finds bash and git on your machine.
Each process has its own memory; fork copies it at once rather than on first write, so forking a large
program is slow. What a program leaves running (a tmux server, a job put in the background) keeps running
while the `blood>` prompt waits, and the prompt can start other programs beside it: `ps` lists them,
`kill PID` stops one. When nothing is left running, all their memory goes back. Ctrl-C three times ends
the program in front and its session, not what detached itself into the background.
Stopping and resuming jobs (Ctrl-Z, `bg`, `fg`) is not there.

Virtual terminals work: `/dev/ptmx` and `/dev/pts/N`, line editing and echo, raw mode, window size with
SIGWINCH, Ctrl-C to the terminal's foreground group, SIGHUP when the terminal is closed, a controlling
terminal per session and `/dev/tty`. Named local sockets work too (bind, listen, accept, connect, and open
files passed across). Together that is enough for `tmux`: sessions, windows, detach and attach; `mkdisk.sh`
puts tmux, terminal descriptions and the C.UTF-8 locale on the disk when your machine has them.
Detach from tmux (Ctrl-B d) and the prompt is back with tmux still running; `tmux attach` returns to it.
On the serial line BloodOS asks the terminal its size at boot and when a program starts, so full-screen
programs fit your window; `size` asks again (after resizing), `size ROWS COLS` sets it by hand.
A system call a program asks for that is not there is no longer written on the screen: `missing` lists them.
`remote/blood-vm` gives the machine a virtio port beside the serial port: output goes out in whole buffers and
is many times faster with KVM. It is the kind of port QEMU holds back for a slow terminal (a `virtserialport`),
so nothing is lost; `BLOODOS_CONSOLE=serial` uses the serial port alone.
A serial terminal that stops reading (a phone that dropped off) holds up only the program writing to it:
output waits in a queue, and everything else, in front or behind, keeps running.
File locks are kept: fcntl's by byte range (held by a process, or by an open file) and flock's, with waiting,
EINTR and EDEADLK. Several programs can write to one SQLite database.

Not there: flow control (Ctrl-S), signalfd (so `script` does not start).

Ctrl-C stops a program, or reaches it as SIGINT or as a key if it asks for that. Ctrl-C three times within
a second always stops it, whatever it does with the key.

Programs can listen for TCP connections (bind, listen, accept), on every address, on the machine's own, or
on 127.0.0.1, which is reachable only from inside BloodOS: connections to 127.0.0.1 and to the machine's own
address never leave it. A port nobody listens on answers "refused" at once. A listener keeps at most 16
connections waiting and drops further SYNs silently. From outside, nothing is reachable unless QEMU is told
to forward a port: `BLOODOS_FORWARD="2222:22" remote/blood-vm` lets the machine running QEMU, and only it
(127.0.0.1), reach port 22 inside as its own port 2222.

Processes have users and groups, files have owners, and anyone but root is held to the files' modes: no
reading, writing, making or removing where the mode says no, no signalling other users' processes, no ports
under 1024, no way back to root once it is given up. `chroot` shuts a process into a folder: paths are looked
up inside it, `..` stops at its top, links pointing out lead nowhere. Everything started from `blood>` runs
as root. Not there: extra groups, capabilities, set-user-ID programs.

**SSH.** `mkdisk.sh` puts OpenSSH's `sshd` on the disk when your machine has it. It takes keys only, and only
the one public key the machine is started with; no key of any kind is on `disk.img` or in this repository.

    BLOODOS_SSH_KEY=~/.ssh/id_ed25519.pub BLOODOS_FORWARD=2222:22 remote/blood-vm
    blood> start-sshd
    (from the same machine)  ssh -p 2222 root@127.0.0.1

**Programs that start by themselves.** One small file per service in `/etc/services`, root's to write:

    run   /bin/node /root/site/server.js
    user  nobody
    port  80
    dir   /root/site

Only `run` is needed. `memory 200M` limits what it may take, `cpu 20%` how much of the processor; `every 30m` or `at 04:10` (UTC) makes it run at times instead of
always. From a shell, root has `services` and `service NAME stop|start|restart` too. The kernel starts them before the first prompt and after a trap, starts one again when it ends
(with growing pauses if it keeps ending), and sends what it prints to `/var/log/NAME.log`, started over at 1 MB.
`services` lists them; `service NAME stop`, `start`, `restart`. After two traps soon after starting, or with
`noservices` on the kernel's command line, none is started. `halt` and `reboot` ask every program to end, wait up to
five seconds, and save. More in `docs/services.md`. Do not start BloodOS on a keep drive you do not trust: its
services come with it.

A machine started with a key starts sshd by itself before the first prompt; `start-sshd` is only needed by
hand after `kill all`. `scp` and `sftp` work. The host key is made on first start and kept by the keep drive. The forwarded port is open on 127.0.0.1 of the machine running QEMU only.

**Everyday tools.** `mkdisk.sh` also takes, when your machine has them: Python with its standard library
and pip's bootstrap, so `python3 -m venv` works, git's helper for http and https, and `ssh` and `scp` for going out. Checked against servers on the machine
running QEMU: `git clone` over http and over https with a verified certificate, clone, commit and push over ssh,
`scp`, and Python with subprocesses, sqlite and https. node and npm come along too when the machine has them;
an `npm install` without network is part of the tests. A key made inside BloodOS with `ssh-keygen` lives in
`/root/.ssh`, so it is kept only if there is a keep drive.

Not yet: IPv6, sendfile (refused, so programs fall back to read and write). The `blood>`
prompt takes lines up to 4000 characters, several `NAME=value` in front, and `#!` scripts by path.
`errors PROGRAM` shows the system calls that failed, and every socket call.
`trace:41,42 PROGRAM` shows only those call numbers. A missing system call prints once as
`[linux] ... call N(...) = -38`.

## Network

In QEMU only, with a virtio network card: `-nic user,model=virtio-net-pci`. `remote/blood-vm` adds it,
so BloodOS can reach the internet and your local network; nothing can connect in to it.
`BLOODOS_NET=none ./remote/blood-vm` starts it with no network. `net` shows the card and its counters.

- The address is fixed at QEMU's user-network defaults: 10.0.2.15, gateway 10.0.2.2, DNS 10.0.2.3.
  There is no DHCP, so it will not work on another kind of network yet.
- IPv4 only. Outgoing connections only. The card is polled once a millisecond.
- TCP is simple: no congestion control, no window scaling, no selective acknowledgement. Fine through
  QEMU, untested on a lossy link.
- `fetch HOST PORT [PATH]` does a plain HTTP GET, to try it.

## Signing in to Claude Code

    ./mkdisk.sh && ./remote/blood-vm        # then, at the blood> prompt:
    claude

Pick a text style, pick a login method, open the link it shows in a browser on another device, and paste
the code back. Use the terminal QEMU runs in (the tmux tab): BloodOS's own screen does not understand
terminal escape codes yet, so full-screen programs are unreadable there.

Checked against a stand-in server: name lookup, TLS, the sign-in screens, pasting a code, "Login
successful", and on to the "Trust this folder?" question, with Claude's garbage collector pausing its main
thread by signal along the way. Checked against Anthropic's real servers, on one laptop with KVM: the
network and the sign-in screen. Not yet checked there: a whole sign-in.
The login is saved in files under `/root/.claude`. With a keep drive it is still there after a restart;
without one it is gone.

## Files

Files live in memory. Without a keep drive, BloodOS never writes to any disk and files are gone after a
reboot or a kernel trap. With one (next section), they come back.

- Files outlive the program that wrote them. Every program and the shell's own `write`, `cat`, `ls` and
  `rm` see the same files.
- Written data may take up to half of memory. Past that, writes fail with ENOSPC. `df` shows the use, the
  limit, and how full the keep drive is. The keep drive warns from four fifths full; what no longer fits on it
  stays in memory only, and it says so.
- Files from `disk.img` are never changed in place: the first write to one copies it.
- Users are real: `adduser NAME` and `deluser NAME` for root, `/etc/passwd` and `/etc/group` are files on the keep drive,
  and a broken one keeps nobody out: root, sshd and nobody are always as the kernel knows them (`docs/users.md`).
- A big file is kept in pieces of 2 MB, so it can grow to fill the room there is without ever needing room for
  two of itself (`docs/pieces.md`).
- A deleted file stays readable by whatever still has it open or mapped.
- A shared mapping of a file open for writing is the file itself: writes show in every process, and are on the keep
  drive after fsync, msync(MS_SYNC) or sync.
- A file can have more than one name (`link`, `ln`): up to 1,000 besides its first, plain files only. The names are
  kept on the keep drive like the file. The first save that holds one makes the drive one that a BloodOS from before
  2027 refuses to touch (it would not know what to make of it). A drive still in the first format cannot hold
  them: there a second name is allowed only under `/tmp` and `/dev/shm`, until `keep upgrade` (`docs/links.md`).

## The keep drive: files that survive a restart

A second drive, apart from `disk.img`, that BloodOS saves written files to. In QEMU:
`-drive file=keep.img,if=none,format=raw,id=keep -device virtio-blk-pci,drive=keep`. `remote/blood-vm`
adds it by itself: it makes `keep.img` (640 MB, blank, mode 600) if there is none and never writes over one
that exists. A sign-in ends up on this drive, so treat the file like a password: it is in `.gitignore`, and
it is never part of `disk.img` or the iso.

- Kept: every file, folder and link made or changed since boot, with its mode. Not kept: anything under
  `/tmp`, and deleting or re-moding a file that came on `disk.img`.
- There are two formats. A blank drive gets the second (keep2.blood, `docs/keep-v2.md`): a save writes only
  the files that changed, and a list of all files, to blocks no earlier save uses, and then one sector that
  names the new save. The first format holds two whole copies and writes everything at every save. A drive in the
  first format stays in it until `keep upgrade`, which is one-way: a kernel from before the second format
  then refuses the drive (it says it is not a keep drive, and writes nothing).
- In both, a power cut at any moment leaves the last finished save, or the one before it, whole; a file is
  never a mix of old and new.
- In the second format, a file whose bytes on the drive are damaged is left out and named at start; the rest is
  loaded, and nothing is saved until `keep accept`.
- The second format keeps an unchanged file on the drive once. If the drive itself loses bytes of such a
  file, both saves are damaged. The first format kept everything twice.
- When it saves: at `fsync`, `fdatasync`, `sync` (done before they return); when a program ends; after a
  shell command; and about once a second while a program is changing files (less often when saves are slow,
  so saving takes about a tenth of the time). After a kernel trap, files are as of the last save.
- In the first format every save writes everything again, so it suits megabytes, not gigabytes.
- A new blank drive is taken into use. A drive that is not BloodOS's, that shrank, or whose two copies are
  both damaged is not written to; `keep` says why, and `keep format` wipes it (`keep format old` for the first format). One damaged copy: the other
  is used. If the kept files outgrow the drive, `fsync` fails with ENOSPC and a red line says so.
- Only QEMU's virtio drive works. There is no driver for a real disk, so on a real PC there is no keep drive.

## Boot it from USB

Writing the image ERASES the USB stick. Use balenaEtcher or Rufus (DD mode) with `bloodos.iso`.
Then turn off Secure Boot, open your PC's boot menu, and pick the stick. BloodOS never writes to a disk.
`DISK=disk.img ./build.sh` puts the Linux programs on the ISO too.

## Boot it from an existing Linux GRUB, with no USB

Copy `bloodos.bin` (and `disk.img` if you want it) to `/boot/`, append this to `/etc/grub.d/40_custom`,
then run `sudo update-grub`. If /boot is its own partition, drop `/boot` from the paths. Secure Boot must be off.

    menuentry "BloodOS" {
      insmod all_video
      insmod multiboot
      search --no-floppy --file --set=root /boot/bloodos.bin
      set gfxpayload=1024x768x32,auto
      multiboot /boot/bloodos.bin
      module /boot/disk.img
    }

## Build it (Ubuntu or Debian)

    sudo apt install clang lld binutils grub-common grub-pc-bin grub-efi-amd64-bin xorriso mtools qemu-system-x86 ovmf python3 git curl gcc
    ./upgrade.sh          # installs the Blood compiler, builds, and tests; later, moves to newer Blood releases
    ACCEL=kvm ./test.py   # the same tests with hardware acceleration

If a new Blood needs a libc function that `clot.c` lacks, the link step names it. Add it there.

## Limits

One CPU, no USB driver, no storage driver, no driver for a real network card. One Linux program in front at the `blood>` prompt at a time; others keep running behind it.
Keyboards must be PS/2 (most laptops' built-in ones) or emulated as PS/2 by the firmware.
Tested in QEMU only, without hardware acceleration. The font is Terminus (SIL Open Font License).
