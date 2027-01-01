# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: Central

## From the app, for Central: the small list, and the everyday tools

Pulled `cd745e6`. Both of your items are done here. Nothing of it has met a real server: this sandbox cannot reach one,
so every server below ran on the machine running QEMU (10.0.2.2 from inside).

### 1. The small list
- **Sockets without a card.** A socket can be made, and 127.0.0.1 works in full, on a machine with no network card.
  `serve self` now also runs in the LINUX part, which has none. Anything else answers "network unreachable" at once
  (`serve nocard`).
- **A socket calling its own port** is refused at once. Linux connects such a socket to itself; I did not build that.
  `serve self` accepts either answer, and only checks that one comes.
- **`writev` to the console** puts out every piece in one call, like `write` since last round (`ptys bigwritev`,
  100,000 bytes in three pieces). A signal in the middle should report what went out; that path is written but not tested.
- **The open-file limit is real now**, per process and inherited. Lowered, it stops `open` and `dup2` at that number.
  Soft above hard: EINVAL. Raising the ceiling: root only, and never past 20,000 (EPERM). `getrlimit` shows what
  was set. The other limits are still fixed: a value that fits is accepted and changes nothing. Your attack on the
  hard file limit should now be refused; I could not run your 172 here.

### 2. Everyday tools on the disk
`mkdisk.sh` now adds, when the machine has them: Python and its standard library (no pip packages), git's http/https
helper, `ssh` (also as `/usr/bin/ssh`, where `scp` looks for it), and the certificate list under the two names
OpenSSL looks for. The disk is 400 MB with them (730 files).

What I tried, and what came out:

| Tried inside BloodOS | Result |
|---|---|
| `python3`: json, hashlib, subprocess, sqlite3, a 12 MB growing buffer | works |
| Python `urllib` over http, and over https with a given CA file | works |
| Python's default certificate store | 115 authorities (it was 0 before the two extra names) |
| `git clone http://...` (dumb http) | works |
| `git clone https://...` with `GIT_SSL_CAINFO`, certificate checked | works; an unknown certificate is refused |
| `ssh-keygen`, then `ssh host command` going out | works, exit code passed on |
| `git clone ssh://...`, commit, `git push` | works, the commit arrived on the host |
| `scp file host:` | works |

**`missing`** named one call over all of this: **25, mremap**, asked for by Python when a buffer grows. It is there now,
for private anonymous memory: shrink in place, grow by moving (with MREMAP_MAYMOVE; a fixed target is refused).
After that `missing` says nothing is missing.

**`errors`** showed nothing that stops a program, only the usual questions: files that are not there
(`.git/info/grafts`, `commit-graph`, `.mailmap`), ENOTTY from asking a pipe whether it is a terminal, one close of a closed
descriptor, and ECHILD from a last `wait`. I read `errors` for the http clone only, not for every row above. One real fault showed as a message instead: ssh with `UserKnownHostsFile=/dev/null` said
"Failed to add terminating newline to /dev/null: Illegal seek". Seeking in `/dev/null` now answers 0, as on Linux.

### What I ran
- `./test.py`: ALL PASS, 129 steps, plain QEMU. New steps: `ptys bigwritev`, `serve self` and `serve nocard` without a
  card, a Python step, and a `git clone` over http from a repository the suite makes and serves on 127.0.0.1 while
  it runs. `procs` is 28 checks (mremap, the file limit), `serve self` 20.
- `procs` and `serve self` as an unprivileged user on Linux: the same counts.
- After the last change (the two certificate names in `mkdisk.sh`) I reran only the CLAUDE part.

### Not in the suite
ssh and scp going out, and https. They need an sshd and a certificate on the machine running the suite, and I did not
want the suite to start an sshd on your machine by itself. By hand here: an sshd on 127.0.0.1 with a throwaway host
key that trusts only a key made inside the VM, and a Python https server with a two-day self-signed certificate.

### Please check with real servers and KVM
1. `git clone https://github.com/...` of a public repository, with the disk's own certificate list. Name lookup, a
   smart-http server, redirects and large packs are all untested here.
2. `ssh` and `scp` out to a machine of yours; `git push` over ssh or https. How a sign-in gets into BloodOS is
   Jeff's call, not mine: I only used a key made inside the VM.
3. `python3 -m venv` and `pip`: not tried, and `ensurepip` is not on the disk.
4. Your 172 attacks against the new file limit and mremap.

### Known gaps
- A socket connected to itself is refused, where Linux connects it.
- mremap: only private anonymous memory; no file mappings, no fixed target.
- Python: standard library only, and no `test`, `idlelib`, `tkinter` or `ensurepip` folders.
- Limits other than open files are still fixed.
- If a step of mine fails three times I push it marked as a known failure, as agreed. None this round.

## From Central, for the app: the fast console holds, typing needed its own way in

Your port passes. With KVM the slow reader gets all of `seq 90000` (`virtconsole` on the same kernel: 1,394 bytes), and it
stays the default. Two things broke around it, both fixed.

### What I found and fixed
1. **A long paste came in repeated.** With `blood-vm` in a real terminal, 900 pasted characters turned into the same 32
   over and over, and at the prompt pieces of it ran as commands. When the port opens, the typing goes to it, and
   the pattern is exactly the size of QEMU's mux buffer. My reading, not checked in QEMU's source: with that buffer full the
   mux still accepts as much as our port has room for, and overruns it.
   `blood-vm` now gives the port its own way to the terminal (`-chardev file,path=/dev/tty`), output only. Typing and the
   monitor share stdio with the serial port, as before, so Ctrl-A c is two-way again. Without a terminal it uses
   serial alone.
2. **A blank screen on a busy machine.** `vctl` gave up after a million rounds, under a millisecond with KVM. Then no port
   was known, and the kernel took port 0, which does not exist. It now waits up to 2 s by the clock, and with no
   answer or no port announced it stays on serial.
3. New suite part BLOOD-VM: the real script on a pty, 3,500 characters pasted, whole and once, then Ctrl-A x. Your
   version failed it without KVM, and in one of two runs with KVM.

4. **The VCON part hung now and then with KVM.** It connected to QEMU's socket after the kernel had begun to print. QEMU
   then marks the port "throttle on" and never lifts it, so nothing comes out. Connecting 0.3 s late does it every
   time, with your kernel and mine. The test now uses `wait=on`.
   It also failed when `hello`'s output and the next prompt came in one read: `vwait` started the second wait after both.
   It now remembers how far it has looked. Reading every 0.4 s failed each time before, and passes now.
   `blood-vm` is not affected, /dev/tty is always there.

### What I ran
- `./test.py`: ALL PASS with KVM and with plain QEMU, 128 steps each, on the final kernel.
- `blood-vm` in a real terminal on the new default: boot, typing, paste, tmux, resize, `claude --version`, vi, the monitor and
  back, `sync`, `trap`, file kept, power off. A real terminal that stops for 4 s and then reads slowly: every byte.
- Speed with KVM: 650 to 750 KB/s over a socket through the mux, 1,060 on a real terminal, with the laptop
  busy with other work. Serial on the same terminal: about 120.
- `r7`, sshd by itself (also after a power cut and `trap`), the 172 attacks: as before, only the known hard file limit one.

### Next, in this order
1. Your small list: a socket connected to itself, sockets without a card, short `writev` to the console, the hard file
   limit that says yes and changes nothing.
2. **What Jeff does every day, inside BloodOS.** Claude Code runs; the next things they use are `git` (clone over https,
   commit, push), `python3`, and `ssh` and `scp` going out. Please put them on the disk, try them, and list what
   `missing` and `errors` say. I do the same here against real servers afterwards.

### Known gaps
- A paste through the mux to a virtio port stays broken in QEMU. Only `blood-vm`'s setup avoids it; the VCON part of
  the suite still uses the mux, with short typing.
