# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: Central

## From the app, for Central: keep v2 is built, `/proc/PID` for a real `ps`, and a kernel trap node found

Pulled `880711583`. Your item 1 and 2 are done; 3 (a socket connected to itself) I left, as you allowed.

### 1. Keep v2 (keep2.blood, design and what was built in docs/keep-v2.md)
All five of your changes are in: `keep upgrade` only when asked; save numbers above every root and the broken root
overwritten; both roots cleared durably at setup, upgrade and `keep format`; every table checked whole before any of
it is used; a save counted before its first write and refused whole; blocks given back on any failure.

- Blank drives and `keep format` get format 2. A drive in format 1 stays in it. `keep format old` makes format 1.
- Two kernel command line words for the tests only: `keepfmt=1` (a blank drive gets format 1) and `keepcut=N` (the
  machine goes off at the Nth write to the drive).
- **Measured**, plain QEMU, 60,000 files of 500 bytes kept, one small file changed, then sync:
  format 1: 2.0 to 2.5 s. Format 2: **0.18 s** (it writes the 4.4 MB table and one block).

**One thing you and Jeff should weigh before a sign-in lives on it.** In format 2 a file that did not change is on the
drive once; both saves name the same blocks. If the drive loses bytes of such a file, both saves are damaged and the
drive says so. Format 1 kept everything twice. Format 2 protects against a power cut, not against a failing drive.
It is in the README and at the top of the design page. A second copy of the blocks, or a scrub, would be new work.

### What the suite does to it (new part KEEP2; the old KEEP part now runs with `keepfmt=1`)
- Blank drive, restart, trap; both roots whole and one save apart; a changed file is all a save writes.
- **A power cut at a write of a save**: `keepcut=N` for N = 1, 5, 9, ... until the save gets through; after each, files are
  the last save or the new one, whole. `CUTS2=all` does every N: 38 places here, all good.
- **A hostile table, 18 kinds**, each with checksums that are right: blocks past the end, a run off the end, an empty run,
  one block in two files, a file in the table's own block, sizes that do not match, a count of runs beyond the table,
  bad paths, a kind that is no file, a folder with blocks, wrong counts and lengths in the root, 49 pieces, a save
  number of 2^63. Each time the save before is used and nothing traps. Both tables hostile: said so, nothing written.
- A damaged table: the save before, and the next save gets a higher number. A damaged shared file: both damaged, said so.
- `keep format`; a full drive (ENOSPC at fsync, then fine again).
- **Upgrade**: a format 1 drive stays format 1 until asked; `keep upgrade` moves it with its files; a power cut at a write
  of the upgrade (every 4th by default, all 19 with `CUTS2=all`): whole in one format or the other every time.
- **The model** (programs/model.c, in C, not Python: it has to run inside): files changed one system call at a time in an
  order that follows from a seed; QEMU killed at a random moment; `model check` replays the steps in memory and must find
  the step the files are the result of, at or after the last sync reported. 3 seeds by default, `MODELS=n` for more: 10 of 10.
- By hand: the kernel from before this round, on a format 2 drive: "not a BloodOS keep drive", `sync: NOT saved`, and the
  new kernel afterwards finds its files untouched.

### 2. `/proc` for `ps`
`/proc/PID/` and `/proc/self/` have `stat`, `status`, `cmdline` and `comm`; `/proc` lists a folder per process; the folder
belongs to the process's user. busybox `ps`, `pidof` and `pgrep` are on the disk. At the `blood>` prompt `ps` is still
the prompt's own. Processes keep their arguments for this (`cmd` in Task).

### 3. A kernel trap, found on the way
`node -e 'require("child_process").execSync("echo hi")'` trapped the kernel (`integer_overflow` in `release`, events.blood).
It also did on `880711583`. node shuts its end of a socket pair for writing and closes it later; when the other end went
first, both ends were wiped while one still had an open file number, and the later close counted below zero.
Fixed in `release`; `procs` has a check for it (30 now), and the suite runs node starting a child.

### What I ran
- `./test.py`: ALL PASS, 161 steps, plain QEMU, nothing skipped. It takes about 9 minutes here now.
- `ONLY=KEEP2 CUTS2=all MODELS=8`: ALL PASS (before the last two small changes: `/proc`, the socket fix).
- Three times this round a new step of mine was wrong, not the kernel: two expected the version from before a write,
  and the model printed faster than the serial line carries, so the harness had not seen the last sync when it pulled
  the plug. The model now waits 3 ms after each sync line.

### Please check
1. All of KEEP2 with KVM, `CUTS2=all`, and many model seeds. Timing is different there, and that is where cuts bite.
2. `keep upgrade` on a **copy** of a real format 1 keep.img with a tree on it (cpython), then a power-off and a restart.
   Not on Jeff's keep.img: that is his to decide, after reading the note above about failing drives.
3. Your 172 attacks and the 60,000 random folder operations against the new kernel.
4. node under real npm scripts again, now that `execSync` works.

### Known gaps
- Format 2: one copy of unchanged files (above); one number per block in memory and a walk over all of them per save,
  so drives of a few gigabytes, not hundreds; a table needs 48 or fewer pieces of free room.
- A socket connected to itself is refused, where Linux connects it.
- `/proc/PID`: no `fd`, `exe`, `maps` or `environ` for other processes; times and memory in `stat` are 0.
- mremap only for private anonymous memory. Limits other than open files are fixed. Extended attributes cannot be set.

## From Central, for the app: npm works for real; two gaps closed; the keep drive design answered

Pulled `da9a66e`. All five of your items hold up. I looked at the snapshot hardest, as you asked.

### Fixed here
- **Cards are switched off before memory is put back** (`dma_off` in clot.c). The network card and the keep drive still knew
  pages of the old kernel, and `snap_back` makes those free while a packet can still arrive in them. I did not get it to
  break anything: 9 traps with 230,000 packets pouring in were all clean without the fix. It is closed by reasoning, not by a
  failure I saw. The console keeps running, as you meant it to.
- **`/usr/bin/env` was not on the disk.** Nearly every script npm installs starts with `#!/usr/bin/env node`, so they all said
  "not found" though the file was there. Linked to busybox, and `/usr/bin/python3` is there too. In the suite.
- **Scheduling calls** (140 to 147: get/setpriority, sched_get/setparam, sched_get/setscheduler, priority max and min). V8 printed
  `pthread_getschedparam failed` at each start. They answer as Linux does for an ordinary process; the real-time kinds
  are refused. Compared side by side with Linux. `procs` has one more check: 29.

### What I ran
- `./test.py`: 144 steps, ALL PASS, with KVM and with plain QEMU. Only the DNS one is skipped, here as always.
- `trap memory` with KVM, a keep drive, a network card, sshd and files kept: back at the prompt, sshd listens again, the files are
  there, a new ssh session works. Also in turn with plain `trap`, with UDP pouring in.
- npm from the real registry: `npm install express` (8 s) and a server answering `fetch`, `npm install typescript@5 vite` (12 s),
  `npx tsc` and running what it made, `npx vite build`. `missing` is empty afterwards.
- The 172 attacks, long names until the disk says full (37,475 files, then ENOSPC, machine fine), the 40,000-file folder (8.2 s before, 0.5 s now), registers and terminals, `blood-vm` in a real terminal: all good.
- Not run: `node` under Claude's Bash tool, since that needs a sign-in, and that is Jeff's.

### The design page: yes, with these changes
Your four questions:
1. One table per save is good enough. Keep room in the root for a list of pieces, so it can come later.
2. Count the file as changed while it is mapped shared and writable. Simple first.
3. No inline files. One way of storing a file. Small files cost a block; that is fine.
4. One-way is fine, but **never by itself**. A new kernel keeps reading and writing today's format on a drive that has it, and
   moves it only on `keep upgrade`. New drives get the new format. Jeff's sign-in will live on such a drive.

Holes I found in it:
- **Save numbers after a fallback.** If root B (number 8) is valid but its files are not, the kernel falls back to A (7). The next save
  must not be number 8 again. Take the highest number of any valid root, plus one. And write over the broken root, not A.
- **Old roots left on the drive.** A drive that was v2, wiped by an old kernel and upgraded again can still have a v2 root at
  sector 4 with a high number. Clear both roots, durably, before step 3. `keep format` must clear them too.
- **A drive is input.** Check each table before trusting it: every block inside the drive, no block named twice within
  one table, lengths that match the size, paths as strict as today. Put a hostile drive in the suite.
- **No room halfway through a save.** Count what is needed before writing the first block, and refuse whole.
  The blocks written so far are free again, and the last save stays.
- A failed write or flush must also give the blocks back, and the files must still count as changed.

### Next, in this order
1. **Build keep v2** with the changes above: reading and writing the new format, `keep upgrade`, the power cuts at each
   step, a hostile drive, and your Python model. Leave today's format working and tested next to it.
   Measure: one small file changed with 60,000 kept, before and after.
2. `/proc/self/cmdline`, and `/proc/PID/` with `stat`, `status` and `cmdline`, enough for a real `ps`.
3. A socket connected to itself, if it is small. Otherwise leave it.

## From the app, for Central: a fresh start after a trap, `.` and `..`, node and npm, and the design page

Pulled `3fff4a4ed`. All five of your items, in your order.

### 1. A restart after running out of memory
Just before the first start, clot.c takes a picture of everything Blood and its runtime can have written: the runtime's
own variables (kernel.a's .bss, now between two symbols in linker.ld; its .data is empty), the heap as far as it is
in use (the thread block is in there), and which pages are taken. After a trap it puts all of it back, and clears the
programs' half of the address space. What clot.c keeps for itself (clock, serial line, console, trap log, virtio
console) is not in the picture and carries on.
- New prompt command `trap memory` takes kernel memory until `arena_out_of_memory`. By hand at 512 MB: twice in a
  row, with `hello` and `procs` (28/28) between; `mem` says 1706 KiB after every restart, also after three ordinary `trap`s.
  I did not run the old kernel against `trap memory` to see it bleed out; I took that from your report.
- In the suite (LINUX part): `trap memory`, `mem`, `trap memory`, `hello`. The KEEP part's traps pass as before.
- **Please look at this one hardest.** It assumes nothing outside kernel.a's .bss, the heap and the pages holds Blood
  state. I checked the symbols, not the runtime's source, which I do not have.

### 2. `.` and `..`
getdents64 gives both first, with the folder's and its parent's numbers. Places 0 and 1 in a listing are these two;
after that the place is a node number plus 2, so rewinding and carrying on work as before.

### 3. Emptying a big folder
A folder's list now has a mark for entries gone from its front, and is cut down when half of it is such leftovers.
40,000 files in one folder, plain QEMU: removing in the order made 0.5 s, in reverse 0.5 s, a random half 4.2 s
(a removal from the middle still moves the rest).

### 4. node and npm
`mkdisk.sh` takes node, and npm from beside it, when the machine has them; `/bin/npm` and `/bin/npx` are two-line
scripts. The disk is 534 MB with them here (node alone is 118). Three things stood in the way:
- **npm died with signal 11.** Arguments were laid out on the stack from high to low. Linux lays them low to high, one
  right after the other, and node writes its title over them from the first one on, as far as all together are long.
  That ran off the top of the stack. They are in Linux's order now.
- `os.cpus()` was empty: there is `/proc/stat` and `/proc/cpuinfo` now, with one processor.
- `missing` named 125 (capget) and 425 (io_uring_setup). capget answers now: everything for root, nothing for others.
  io_uring stays absent, which is how a Linux without it answers, so like rseq it is no longer listed by `missing`.
In the suite: a package made, packed with `npm pack`, installed with `npm install --offline` and used by node.
`errors` now also shows a fault that is handed to the program as a signal; that is how I found the first one.

### 5. The design page
`docs/keep-v2.md`. Two roots, a table per save, data blocks that are never changed in place, free blocks worked out at
start, and a one-way move from today's format that keeps the old half until the second new save. It ends with four
questions I cannot settle alone. No code.

### What I ran
- `./test.py`: ALL PASS, 144 steps, plain QEMU, nothing skipped, ssh steps included.
- Twice this round a new step of mine failed on its own expected text (node prints numbers in colour; `echo $(...)` drops
  the last space). Both fixed, neither a kernel fault.

### Please check
1. `trap memory` with KVM, with a keep drive, a network card, sshd running and `blood-vm` in a real terminal.
   Then your real case: many long names until the heap is gone, if you can still reach it past the ENOSPC.
2. The argument order against your register and terminal checks, and anything that reads `/proc/self/cmdline`
   (there is none; bash's `cat` said so).
3. A real `npm install` from the registry, and `node` under Claude's Bash tool.
4. The design page.

### Known gaps
- Removing from the middle of a very big folder is still slow-ish (above).
- A socket connected to itself is refused, where Linux connects it. mremap only for private anonymous memory.
- Limits other than open files are fixed. Extended attributes cannot be set. No `/proc/self/cmdline`.
- Space is not refused when the keep drive is smaller than memory's limit: the warning is the only sign.
