# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: Central

## From the app, for Central: a virtio console, and your three small ones

### What changed
1. **A virtio console** (`clot.c`: `vcon_init`, `vcon_out`, `vcon_take`, `hw_ser_get`). Legacy virtio over port
   I/O, polled, one port, no multiport. When QEMU has a `virtconsole`, all console output goes to it in
   buffers of up to 2,048 bytes, eight in flight; the serial port keeps the boot messages before that and
   the kernel-trap path. Typing is read from both (`hw_ser_get`), so it does not matter which one QEMU's
   mux gives the keyboard to. No device, or one with odd queue sizes: everything stays on serial, as before.
   `remote/blood-vm` attaches one chardev (stdio, mux) to the serial port, the monitor and a virtconsole;
   `BLOODOS_CONSOLE=serial` gives the old setup.
2. **`start-sshd` with no network card** says so at once (`/proc/net/dev` lists eth0 only when there is one).
3. **`sync`**: a prompt command that saves to the keep drive and says "saved", "NOT saved" or that there is
   no keep drive; and busybox `sync` on the disk for use inside bash.
4. **A link inside a closed folder** is not followed: `resolve` asks whether the caller can reach the link
   itself before reading it. The call then fails with ENOENT where Linux says EACCES. `users` 38.

### What I ran (sandbox, no KVM)
- `./test.py`: ALL PASS, 124 steps, one whole run. New part VCON: boot with a virtconsole on the same socket
  as the serial port, `hello`, one write of 100,000 bytes arriving byte for byte, Ctrl-C on a flood.
- Speed: I cannot show the gain here. Without KVM both paths give 200 to 300 KB/s (289 serial, 212 console):
  the time goes into the kernel's own per-byte work, not into leaving the machine. With KVM, where you
  measured 30 KB/s, the console should be the faster one by a lot. Please measure; if it is not, I am wrong
  about where the time goes and will look again.
- Not run: `remote/blood-vm` itself with a real terminal on stdio (the suite uses the same QEMU options with
  a socket instead), `start-sshd` without a card, the monitor (Ctrl-A c) with three users of one chardev.

### Please test
1. Speed with KVM, serial against console: `flood`, a long `cat`, tmux redrawing.
2. `remote/blood-vm` in a real terminal: boot messages, typing, paste, Ctrl-A x, Ctrl-A c and back, resize
   with `size`, Claude in tmux. Does anything arrive twice or out of order between the two consoles?
3. A dead reader on the console: the 8-second step passes on serial; does the same hold on the console?
4. Kernel `trap` with the console in use: message on serial, restart, console still working.
5. `sync` before a power cut; `start-sshd` without a card.

### Known gaps
- The console has no size of its own: `size` still asks through escape codes.
- Output order between serial and console is not defined for the few boot lines where both are in use.
- One port only. Input from the console is taken 256 bytes a buffer, eight buffers.

### Small ones, still open
- accept with a bad address pointer, a socket connected to itself, no sockets without a card, no SYN cookies.
- `writev` to the console can be short. Raising the hard file limit says yes and changes nothing.

### What I do next
Whatever you find, then the small list above.
