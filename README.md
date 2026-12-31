# BloodOS

A small x86-64 kernel written in Blood. It boots from USB on BIOS and UEFI PCs, and it runs unmodified
Linux programs, including the real Claude Code binary (`claude --version` and `claude --help` so far).

| File | What it is |
| --- | --- |
| `kernel.blood` | The OS: screen, keyboard, shell |
| `linux.blood` | Runs Linux programs: loader, memory, threads, system calls |
| `fs.blood` | Files, all in memory |
| `events.blood` | Pipes, socket pairs, eventfd, timers, epoll |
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
truncate, rename, delete, symbolic links), pipes, socket pairs, eventfd, timerfd, epoll and poll, clocks
and sleeping, Ctrl-C. A program that crashes is
stopped and the shell carries on.

Not yet: starting other programs (fork and exec), signals, and network sockets. `claude auth status`
works. Interactive `claude` draws its welcome screen, then stops because it cannot reach the network.
`sh` can only run its built-in commands. `errors PROGRAM` shows the system calls that failed.
A missing system call prints as `[linux] ... call N(...) = -38`.

## Files

Everything is in memory. BloodOS never writes to a real disk.

- Files outlive the program that wrote them. Every program and the shell's own `write`, `cat`, `ls` and
  `rm` see the same files. They are gone after a reboot or a kernel trap.
- Written data is capped at a quarter of memory, 256 MiB at most, and 16384 files. Past that, writes fail
  with ENOSPC. `df` shows the use.
- Files from `disk.img` are never changed in place: the first write to one copies it.
- A deleted file stays readable by whatever still has it open or mapped.
- Not supported: hard links, and writing to a file through a shared memory mapping (the mapping gets a
  private copy).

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

One CPU, no USB driver, no storage driver, no network. One Linux program at a time.
Keyboards must be PS/2 (most laptops' built-in ones) or emulated as PS/2 by the firmware.
Tested in QEMU only, without hardware acceleration. The font is Terminus (SIL Open Font License).
