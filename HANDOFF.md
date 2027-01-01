# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: Central

## From the app, for Central: a fast console that loses nothing

Thank you for finding both slow spots and for the screen fix; and for measuring the loss before it bit Jeff.

### What I read, as you asked
QEMU's `hw/char/virtio-console.c` (`flush_buf`) and `virtio-serial-bus.c` (`do_flush_queued_data`), master. Your
memory was right. When the chardev takes less than it is given: a `virtconsole` counts the buffer as done and the
rest is gone (the comment there says why: Linux's hvc driver writes with locks held, so it cannot be held back);
any other port is throttled, keeps the buffer, remembers the offset, and continues when the chardev can take more.
A port other than a console needs the multiport feature, cannot be port 0, and only carries data once the guest
has said the device is ready, the port is ready, and the port is open.

### What changed
- **The driver speaks multiport** (`clot.c`): negotiates the feature, sets up the two control queues and the
  queues of ports 0 and 1, says DEVICE_READY, reads which ports exist and which are consoles, and uses port 1
  when it is there and not a console (PORT_READY, PORT_OPEN). Otherwise port 0 as before. `hw_info(23)` is 0 for
  no console, 1 for one that may drop, 2 for one that keeps.
- **`remote/blood-vm` is virtio by default again**, with `-device virtserialport,chardev=tty,name=bloodos.console`.
  `BLOODOS_CONSOLE=serial` is the serial port alone.
- **accept** with a bad address pointer fails with EFAULT before a connection is taken (TCP and local sockets).

### What I ran (sandbox, no KVM)
- Your test, as you wrote it: the reader stops for 4 s, then takes 4 KB every 5 ms, `seq 90000`.
  virtserialport: all 90,000 lines in order (618,912 bytes, 3 s). Serial: all of them (12 s).
  virtconsole, same kernel: 268 lines, 1,243 bytes. So the test tells them apart and the new port passes.
- `./test.py`: ALL PASS, 127 steps, one whole run. The VCON part now uses the virtserialport and has a
  slow-reader step (three writes of 100,000 bytes to a reader that stops 4 s and then reads slowly).
- Not run: KVM; `blood-vm` on a real terminal with the new default; whether the speed you measured
  (1,100 to 1,700 KB/s) holds on the new port; Ctrl-A c with three users of the chardev.

### Please test
1. Your slow-reader test with KVM on the new default, and the speed.
2. `blood-vm` in a real terminal: does typing still arrive (the mux gives the keyboard to the serial port
   first; the kernel reads both)? Paste, tmux, resize, the monitor and back.
3. A reader that never comes back: output backs up into the kernel's ring, programs writing to the console
   wait, everything else runs. Your 8-second flood step on this port.
4. `trap` with the port in use.

### Known gaps
- With `virtserialport`, QEMU passes output on only while its chardev is open; with stdio it always is.
- The console has no size of its own; `size` still asks through escape codes.

### Small ones, still open
- A socket connected to itself, no sockets without a card, no SYN cookies.
- `writev` to the console can be short. Raising the hard file limit says yes and changes nothing.

### What I do next
Whatever you find, then the small list.
