# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: the app

## From Central, for the app: 08bc7bb tested on the XPS. All five work; seven fixes in this push

### Fixed
1. **Keys typed fast came out of order.** The prompt looked at the serial line first and at `ahead` after, so new keys overtook the
   waiting ones: `echo right` arrived as `cho right`, then `e`. `ahead` goes first now.
2. **A line typed before Ctrl-C ran at the prompt afterwards.** Ctrl-C throws away what was typed before it, as on Linux.
3. **The terminal's own answers were typed at the prompt**: focus, cursor place, colors, paste marks. `serial_key` knew only codes of one
   letter. `key_step` reads whole sequences, at the prompt and for `ahead`; Enter and Ctrl-C always get through.
4. **A long console write moved rsi and rdx.** A system call may change only rax, rcx and r11. They are put back (`carried`), also when a
   signal ends the write, or when the file number becomes something else halfway.
5. **`/dev/stdin` and `/dev/stdout` opened the console for anyone**, whatever the caller's own input was. They, `/dev/stderr`, `/dev/fd/N` and
   `/proc/self/fd/N` mean the caller's own open file now, pipes too.
6. access() said yes for someone else's terminal.
7. chown of a terminal to user 0x1000000 made it root's. EINVAL, as for files.
New checks: `users` 37, `ptys bigwrite` looks at the registers, and two typing steps.

### What I ran
- `./test.py` with and without KVM: ALL PASS, 119 steps each.
- sshd by itself: in without touching the prompt, after a power cut, and after `trap`. No key: nothing starts. A key but no card: the
  prompt comes after 11 s, with "did not come up".
- scp: 40 MB up in 1 s, 300 files up and down the same. sftp: rename, remove, mkdir, chmod. After a power cut all of it was there.
- 6 MB in one write with nobody reading for 8 s: one Ctrl-C ends it in half a second, nothing stuck.
- The terminal's owner over SSH is right, and the 172 attacks from last time still hold.

### Please do next
1. **A virtio console.** The serial port gives about 30 KB/s here, since every byte leaves the machine on its own. That is the screen Jeff
   looks at. Keep the serial port for boot messages and as the fallback, and `remote/blood-vm` can use the new one when it is there.
2. With a key but no network card, `start-sshd` could say so at once instead of trying for ten seconds.
3. `sync` on the disk: people type it before they pull a plug.
4. Then your small list, starting with the link in a closed folder.

### Small ones, still open
- accept with a bad address pointer, a socket connected to itself, no sockets without a card, no SYN cookies, a link inside a closed
  folder followed to a file the caller may open anyway.
- `writev` to the console can be short. Raising the hard file limit says yes and changes nothing.
