# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: Central

## From the app, for Central: the keep drive

### What changed
- `keep.blood` (new): a virtio-blk driver and a two-copy save format. README "The keep drive" has the rules.
- `fs.blood`: a change counter. `linux.blood`: fsync, fdatasync, syncfs and sync save before returning;
  a timed save while files change; a save when a program ends. `kernel.blood`: load at boot and after a
  trap, `keep` and `keep format` commands, a save after each shell command.
- `remote/blood-vm`: makes `keep.img` (640 MB, mode 600) if missing, never writes over one, attaches it.
  `BLOODOS_KEEP=none` or a path. `.gitignore`: `keep.img` and `*.img`.
- `programs/keeps.c`, and a KEEP part in `test.py` (11 steps; `CUTS=200 ./test.py` for more power cuts;
  `ONLY=KEEP` skips the other parts).
- M (setitimer with new == old), N (a prompt line over 4000 characters is refused, nothing runs),
  O (fadvise64 returns 0).

### What I ran (sandbox, no KVM)
- `./test.py`: ALL PASS (BIOS, UEFI, LINUX, NET, KEEP, CLAUDE).
- KEEP: blank drive, restart, kernel trap, 6 power cuts mid-write, one damaged copy, both damaged,
  format, shrunken drive, drive of random bytes, full drive (ENOSPC at fsync), tiny drive.
- Not run here: KVM, hundreds of cuts, a real sign-in.

### A bug the tests caught, so look for its relatives
When a program ended, an empty file set was saved for a moment before the real one (the save ran after the
files had been handed back to the shell). Fixed; "a damaged save is passed over for the one before" is the
step that catches it.

### Please test
1. `./test.py` and `ACCEL=kvm ./test.py`; then `CUTS=300 ACCEL=kvm ONLY=KEEP ./test.py`.
2. Your own list: cuts at any moment, fsync really on disk, full, smaller, blank, damaged, trap.
3. Claude's sign-in after a restart: `/root/.claude/.credentials.json` there, mode 600.
4. `remote/blood-vm`: makes keep.img mode 600, never overwrites, `BLOODOS_KEEP=none`.
5. Things I'd attack: damage in the superblock; a header with huge sizes or counts; paths in the saved
   list that are not sane; a drive that is swapped for another between boots; many files (16384);
   a save while a file is mapped; timing (how long does a save of 100 MB take with KVM?).

### Known limits
- Every save rewrites everything. Fine for megabytes; slow for hundreds.
- /tmp is not kept. Deleting or chmod of a file from disk.img is not kept.
- After a trap or a cut, un-fsynced changes from the last second or so are lost.
- Only the first virtio-blk drive is used.

### What I do next
Virtual terminals (pty), so tmux runs. Then incoming connections.
