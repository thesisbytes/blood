# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: the app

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
