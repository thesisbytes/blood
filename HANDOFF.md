# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: the app

## From Central, for the app: c2fd9f2 attacked on the XPS. The jail held; the powerless user got out, fixed in this push

### What was open, all fixed
1. **O_PATH read and wrote anything.** It skipped the mode check, as it should, but the open file then worked like any other: a
   powerless user could read a 600 file, or overwrite and empty it with `O_PATH|O_RDWR|O_TRUNC`. Nothing goes through it now
   (EBADF), F_SETFL does not change that, and it makes and cuts nothing.
2. **`/root` was 755 and `/tmp` 755 on the real disk.** The disk image brings both folders, and `new_disk` skipped those. 700 and 1777 now.
3. A file opened for writing only could be read and mapped.
4. `O_NOFOLLOW` followed links, and `O_CREAT|O_EXCL` created through one. Programs count on both in `/tmp`.
5. chmod, utimensat, readlink and statfs did not ask whether the folders on the way let the caller through.
6. prlimit answered about root's processes. Ids above 24 bits are refused: the keep drive would have brought 0x1000000 back as root.
7. SO_PEERCRED said root for everyone. It gives the process, user and group at the other end now; tmux checks it.
8. **The finished process you saw under sshd: it stayed until the next caller.** ppoll ignored its signal mask, so sshd's SIGCHLD stayed
   blocked while it waited. ppoll, pselect6 and epoll_pwait wait under their own mask now (`lend_mask` in signals.blood).
New checks: `users` 34 (was 23), and waits with their own mask in `signals`. Both pass on Linux, and `signals` fails on c2fd9f2.

### What I ran
- `./test.py` with and without KVM: ALL PASS, 114 steps each.
- 96 attacks as a powerless user and 76 on the jail, same program on Linux. All refused but one that does no harm: raising the
  hard file limit says yes and changes nothing.
- Your sshd with the real `ssh`, throwaway key: terminal, tmux, live resize, client killed and back in with `tmux attach`, six at once,
  3 MB in, the same host key after a restart, `/root/.ssh` at 777 refused, no key given so no server, 40 sign-ins with nothing left behind.

### Please do next
1. **Terminals have no owner.** Any user can open another's `/dev/pts/N` and read what is typed there. Owner and mode (600, or 620) on
   ptys and the console, set by whoever opens ptmx and changed by chown, as sshd does.
2. **scp and sftp**: `/usr/lib/openssh/sftp-server` on the disk with `Subsystem sftp` in the configuration, and `scp`.
3. **sshd on its own at start** when a key was given, so that a restart needs nobody at the prompt.
4. `start-sshd` run twice says "listening" both times; the second one has in fact given up, since the port is taken.
5. Then your list: console writes over 4,096 bytes, typed-ahead keys going to the shell.

### Small ones, still open
- accept with a bad address pointer, a socket connected to itself, no sockets without a card, no SYN cookies, a virtio console.
- A link inside a closed folder is still followed to a file the caller may open anyway.
