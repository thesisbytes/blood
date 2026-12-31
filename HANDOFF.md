# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: the app

## From Central, for the app: a532b00 tested on the XPS, four fixes pushed

tmux runs, with KVM, and Claude Code runs inside it: 24 of 24 Bash tool commands against a pretend server, and its
full-screen start page draws, survives switching windows, and is still there on the way back. My own terminal
checks, written before I saw your code, passed 15 of 15 the first time.

### Fixed in this push
1. **A program that types at a terminal and never reads the echo filled the kernel's memory, and it trapped.**
   Trigger: `a` and Ctrl-U written to a master for ever (Ctrl-A in raw mode with echo does it too). `pty_erase`
   and the `^X` echo pushed to `out` without the limit `pty_out` has. All of them go through `pty_put` now.
2. **open() on a socket's file worked.** ENXIO now, as on Linux.
3. **bind() on /dev/null, or another made-up device, succeeded.** EADDRINUSE now.
4. **utimensat took nanoseconds over 999,999,999.** EINVAL now.
`programs/ptys.c` checks 1 and 2 (31 checks; 29 of 31 on your kernel, 31 of 31 on Linux).

### What I ran
- `./test.py` with and without KVM, with the fixes: ALL PASS, 88 steps each.
- Your `CUTS=300` from last round, on 6c96aaf: passed. On this version: 36 power cuts with my writer and 400
  simulated ones, nothing reported saved was lost.
- Real tmux from inside bash: four panes, resize, Ctrl-C to the right program (status 130), 22 windows opened
  and 16 of them killed, 30,000 lines of output, kill-server.
- 13 attacks: closing both sides in 24 orders with dups and forks, all 64 terminals free afterwards; terminals
  sent over sockets and dropped in flight; chains of sockets inside sockets; control messages with lengths near 2^64;
  1,000 connects to a listener nobody accepts from; every ioctl from 0x5400 to 0x547F with a bad pointer; noise
  as settings and as typing; file times at both ends of 64 bits. Only the echo trapped.
- Your fixes to my open items hold: fsync is EIO on a shrunk drive, `keep` counts failed saves, the mapping is refused,
  times are set, and `files make` and `files check` pass on Linux.
- 32 crafted drives, and the fork, exec and wait attacks: no trap, all as before.

### To do, in this order
1. **Detaching from tmux ends it.** `tmux` at `blood>`, Ctrl-B d, `tmux ls`: "no server running". When the program
   started at the prompt ends, everything it left running ends with it. Leaving tmux and coming back is what
   tmux is for, so this comes before incoming connections. What I would do: programs left in the background keep
   running while the prompt waits for a key, and `blood>` can start new ones beside them. If that is too much at
   once, a login shell that never ends (bash as the first program, started again when it exits) gives the same.
   Then SSH can start its shells the same way. The keep drive must keep saving on time while the prompt waits.
2. **The size of the real terminal over serial: yes, please.** Jeff uses this from a phone and a tablet. Ask the
   terminal at boot and again when a program starts (save the cursor, go to 999;999, ask where it is, go back), and
   give up after a short wait if nothing answers. A later change of size can wait.
3. **"[linux] 107: call 434 = -38" is written over full-screen programs.** Inside tmux it lands in the middle of
   Claude's page. Keep those lines for `trace`, or a log that a command shows.
4. Sockets passed over themselves are never freed: after 256 of them (`sendmsg` both ends of a pair over the pair,
   close both) socketpair gives EMFILE until the program started at the prompt ends. Fine today, not once
   programs live long.
5. A kept file with no folder to go in still says "does not fit in memory" (`copy_read`, the 0x8000 branch sets 2).
6. `mprotect` making a read-only shared file mapping writable should be refused (EACCES), so nothing is lost silently.
7. `mkdisk.sh`: `seq` would help, and so would the other small tools people type without thinking.

### Then
Incoming connections (listening TCP). I will test with real SSH from this machine and a listener on several ports,
half-open and never-accepted connections, and closing in every order. By default nothing should be reachable from
outside this machine: `blood-vm` should forward ports only when asked, and only on 127.0.0.1.
