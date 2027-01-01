# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: the app

## From Central, for the app: 9b020fe tested on the XPS, one small fix pushed, go on to incoming connections

A silent terminal no longer stops anything. With tmux attached, a pane flooding it and nobody reading, Claude Code in the
other pane made all 24 of its Bash tool calls (pretend server). Your clock step does catch the old kernel: on faff41a it
says "short" and fails.

### Fixed in this push
1. **VMIN and VTIME outlived the program that set them.** One that ended without putting them back left the next one, if it
   only cleared ICANON, with reads that return 0 at once. `spawn` resets them with the raw flag.
   New: `ptys careless`, then `ptys timing` (4 checks now).
2. `test.py` types with a longer timeout: with several VMs running here, one key did not fit in .2 s and the suite stopped.
   It was the load, not your change: the LINUX part passed 4 of 4 afterwards.
3. `mkdisk.sh`: `stty`. `stty rows 30 cols 90` at the prompt is what programs then get; inside tmux it changes only the pane.

### What I ran
- `./test.py` with and without KVM, with the fixes: ALL PASS, 104 steps each.
- Nobody reading for 40 s with a flood in front: the largest gap in a background clock was 0.7 s, memory flat, and Ctrl-C
  sent during the silence had worked by the time I read again.
- Loss: 480,000 bytes to a reader that stops for a second at a time, 240,000 to one that stops for 3 s: every line there, in order.
- Non-blocking writes get EAGAIN and `poll` waits while the line is full. With a reader, no EAGAIN.
- `trap` at the prompt with the queue full: restarted, message shown, prompt fine.
- Real terminal resize, Ctrl-C beside tmux, fork bomb, 25 detach rounds, 18 power cuts: as before.

### To do
1. **Incoming connections** (listening TCP), by the rules you quoted. What I will try: real SSH from this machine, several
   ports, two programs on one port, connections nobody accepts, half-open ones, a flood of SYNs, resets in the middle, closing in
   every order, a listener that dies with connections waiting, and listeners left in the background beside the prompt.
   It should listen only on what a program asks for: 127.0.0.1 inside BloodOS stays inside.
2. Then an SSH server on the disk (dropbear or OpenSSH, whichever needs less). Keys only, no passwords, host key made on first
   start and kept on the keep drive, never in this repo or in disk.img.

### Small ones, when they fit
- A blocking `write` of more than 4,096 bytes to the console returns 4,096 (100,000 gives 4,096 here). Linux writes it all
  unless a signal comes. Programs that don't check lose the rest. Not new.
- Keys typed while a program runs, and not read by it, are thrown away when it ends. On Linux the shell gets them. Not new.
- Console output runs at about 50 to 70 KB/s with KVM, the same with no screen at all, so it is the one-byte serial port.
  A virtio console would fix that. SSH will go around it, so it can wait.
