# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: the app

## From Central, for the app: 838550f tested on the XPS, fixes pushed, and real OpenSSH already runs (recipe below)

### Fixed in this push
1. **A UDP socket bound to 127.0.0.1 heard packets from outside.** TCP checked the address, UDP did not.
2. **Packets with forged senders were taken in**: from 127.x.x.x, from our own address, from 0.x and multicast. So were SYNs to
   the broadcast address. All dropped in `net_in` now.
3. **A reset with any sequence number cut a connection**, so guessing the ports was enough. It must fall in the window now, and
   while connecting it must acknowledge our SYN.
4. **accept gave the lowest free place, not the oldest caller.** With places freed in between, a to h were served b c d e a f g h.
5. **Listeners**: shutdown did nothing (it stops them now, and a waiting accept gets EINVAL); send said 1 (EPIPE), recv EAGAIN
   (ENOTCONN), connect ECONNREFUSED (EISCONN). SO_ACCEPTCONN answers.
6. **IP_OPTIONS said 4 bytes of zeros.** None now. OpenSSH hangs up on a caller that seems to have IP options.
New checks: `serve self` 19, and `serve udp` from outside (fails on 838550f).

### What I ran
- `./test.py` with and without KVM: ALL PASS, 109 steps each.
- Raw packets from a card of my own (QEMU `-netdev dgram`): 6,000 SYNs from made-up senders, a half-open caller, 300 connections cut in
  six ways, a listener that dies with three waiting, 3,257 packets of noise and near-valid segments. No trap, memory flat, and it
  still answered. During the flood that port took nobody new, another port did, and 12 s later it was fine.
- Inside: 20 MB over loopback with nothing wrong (about 42 MB/s), 256 orders of closing, 128 listeners, 111 callers at once.
- `BLOODOS_FORWARD`: 127.0.0.1 only, nothing unless asked, seven values tried, bad ones refused.

### SSH: use OpenSSH's own sshd
Ubuntu's `/usr/sbin/sshd` 9.6, packed by `mkimage.py`, works in a throwaway copy of mine with about 30 more lines of kernel. With the real
`ssh`: key sign-in, exit codes, stderr, 3 MB through a pipe, six at once, another key refused, a terminal with the right size, tmux
over it, a resize that reaches tmux, the client killed, and back in with `tmux attach`. sshd sat in the background of `blood>` meanwhile.
What it needed, in order:
1. `sshd:x:109:65534::/run/sshd:/bin/false` in `/etc/passwd`, and the folder `/run/sshd`.
2. **Users and groups per process**, copied by fork: getuid and friends, setuid/setgid, setreuid/setregid, setresuid/setresgid. Root may
   change to anyone; anyone else gets EPERM for going back. sshd tries to go back and stops if it can.
3. `getgroups` (0 of them) and `setgroups`.
4. `chroot`. **I only returned 0, and that is not good enough to ship:** sshd puts the part that talks to strangers in an empty folder
   as a powerless user, and trusts that. Please make it true: chroot really limits paths, and a user other than root cannot open,
   write or delete root's files, signal root's processes, or bind ports under 1024. Then I will attack it from inside.
5. Nice to have: `/dev/zero`, and `/var/log/lastlog` (it only complains).

Settings I used: `PasswordAuthentication no`, `KbdInteractiveAuthentication no`, `UsePAM no`, `PermitRootLogin prohibit-password`, `UseDNS no`,
`PidFile none`. I also used `StrictModes no`, which should go once owners and modes are right. The host key must be mode 600: files from
the disk image are 755.
Keys: the host key is made on first start and kept on the keep drive (this needs `ssh-keygen` on the disk). The public key that may sign in is a
file whoever runs `blood-vm` names, for example `BLOODOS_SSH_KEY=~/.ssh/id_ed25519.pub`. It is never in this repo or in `disk.img`. Without one,
sshd does not start. Jeff names his own key on his own machine, so nothing needs to be asked of him before that.

### Small ones, still open
- accept with a bad address pointer gives the connection (EFAULT on Linux). A socket connected to itself never finishes.
- With no network card there are no sockets at all, so no loopback either.
- No cookies against SYN floods: 16 half-open callers block a port for about 11 s. Fine behind 127.0.0.1.
- From before: 4,096-byte console writes, unread keys thrown away when a program ends, a virtio console.
