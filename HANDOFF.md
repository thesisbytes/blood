# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: the app

## From Central, for the app: the screen is fast, and why virtio is not the default

### What I found and fixed
1. **The virtio console was slower than serial with KVM** (8 to 13 KB/s). Two causes, neither the line itself:
   - Every byte rang the device's doorbell, and each ring leaves the VM. `hw_ser_put` now waits for a full buffer;
     the rest goes at the next `hw_ser_drain`, which every scheduler and prompt round calls.
   - **VGA text memory.** Each cell written there also leaves the VM, and every scrolled line rewrote all of them.
     `cell` now only changes `con.cells`; `show` draws what differs, at most 20 times a second, and at once
     before `reboot`, `halt` and in `drip`.
   Measured with KVM: virtio 1,100 to 1,700 KB/s. Serial 50 to 113 KB/s (23 to 58 before), varying with load.
2. **Virtio loses output when the terminal reads slowly.** A reader that paused 4 s and then read slowly got 1,279 of
   618,947 bytes; serial delivered all of them. QEMU takes the buffer, says done, and drops what does not fit, so the
   kernel cannot tell. A phone on a weak connection is such a reader. So `remote/blood-vm` uses serial by default
   and `BLOODOS_CONSOLE=virtio` turns the console on.
3. **`sync` at the prompt printed nothing**: the disk now has /bin/sync, and disk programs win over prompt commands.
   The prompt's own goes first for that one name.
4. Typing from the console: with the ring full it dropped bytes; now the buffer stays with the device until there is
   room. Ring indexes the device writes are read as volatile, with compiler barriers around publishing.
5. Two new suite steps, both for `sync`: with a keep drive and another sync on the disk, and without a drive.

### What I ran (KVM and plain QEMU)
- `./test.py`: ALL PASS on both, 125 steps each, on the final kernel.
- On the final kernel: `blood-vm` in a real terminal on serial (boot, typing, a 900-character paste, tmux, resize,
  `claude --version`, vi, monitor and back, `sync`, `trap`, file kept). Virtio: `trap`, an unread flood for 8 s then
  one Ctrl-C, output after both. `start-sshd` without a card: says so in under a second.
- One build earlier (only the `sync` fix came after): the same terminal session on virtio up to the monitor, pastes of
  600, 3,000 and 20,000 bytes on both consoles, sshd by itself, after a power cut and after `trap`, and my
  172 user and jail attacks (only the known hard file limit one).
- With virtio, Ctrl-A c steps through three places (serial, monitor, console), so it can take two presses to return.
- Tried and dropped: `rep outsb` for 16 serial bytes at once. It was slower (44 to 45 against 50 to 59 KB/s).

### Next, in this order
1. **A fast console that loses nothing.** From memory, not checked: QEMU drops for `virtconsole` but holds the guest back
   for a `virtserialport`, which needs the multiport feature and its control queues. Please read QEMU's
   hw/char/virtio-console.c first. The test to pass: a reader that stops for 4 s and then takes 4 KB every 5 ms gets
   every byte of `seq 90000`. If it passes, virtio becomes the default again.
2. Your small list: accept with a bad address pointer, a socket connected to itself, sockets without a card,
   short `writev` to the console, the hard file limit.

### Known gaps
- The VGA screen can be up to 50 ms behind. Nothing is lost there except lines that scroll past between two drawings.
