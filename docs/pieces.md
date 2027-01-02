# A file in more than one piece

Asked for by Central after hard links: a file's bytes were one run of memory, so a file that could not grow where it
lay was copied to a bigger run, and for that moment needed room for two of itself.

**Where this stands.** Central took the plan apart (its four answers and six changes are worked in below). Built:
both halves: "As built: memory" and "As built: the keep drive, piece by piece" at the end.

## What there was

- A file's node has `data` (an address), `cap` (room, whole pages) and `size`. A file of the disk image points into
  the image (`ram` false) and is never changed there; the first write copies it into memory of its own.
- `disk_reserve` grows a file: in place if the pages after it are free (`Hw.file_extend`), else a new run of double
  the size and a copy. The copy is the problem: a 200 MB file on a 512 MB machine cannot move.
- Everything else reads `data + position`: about 25 places (listed at the end).

## The plan

**Pieces of 2 MB.** A file of its own memory is a row of pieces. Every piece but the last is exactly 2 MB (512 pages);
the last is as many whole pages as it needs and grows like a file does today, up to 2 MB. A position leads to its
piece by division, with no search. A full piece never moves again and is never copied; growing a file allocates
pieces, and at worst moves the last one: at most 2 MB copied, whatever the file's size.

Why 2 MB and not single pages: a 256 MB file is 128 entries, not 65,536 (512 KB of kernel memory for one file), and
reading or writing crosses a border once in 2 MB. Why not bigger: a run of 512 free pages is easy to find in memory
that many small files have cut up; a run of 16,384 is what fails today.

**What it costs a small file: nothing.** The first piece *is* today's `data` and `cap`. Further pieces are in a map
from file number to a list of addresses, and a file under 2 MB is not in that map. No new field in a node. Reading
and writing such a file takes one comparison more than today. On the keep drive nothing changes for it.

**Files of the disk image and `exec` stay as they are.** An image file is one run inside the image, of any length,
borrowed and never changed; it has no pieces and needs none (nothing grows it: the first write copies it out, and
that copy is made piece by piece, so it no longer needs one run as long as the file either). `exec` borrows image
pages in place, sixteen at a time, exactly as now. A program that is a file of its own memory (something compiled or
downloaded here) is mapped page by page through the same lookup as any mapping. The loader's own reads (the ELF header, the program headers, the interpreter's name, a `#!` line) go
through the same lookup, a byte at a time, wherever in the file they are: `patchelf` puts headers and names at the
end of a file, and such a program must go on running. More than 64 KB of program headers are refused, as on Linux.

**One way in.** One function answers "where is position P of file N, and how many bytes from there are in the same
piece". Nothing else may add a position to `data`. So **`Hw.copy` never runs over a border**: every read and write
becomes a loop of copies that each end at a border or at the end of the request; for a file of one piece the loop
runs once.

**`mmap`.** Mappings are already made one page at a time, when the page is touched. A piece is whole pages and 2 MB
is a whole number of pages, so a page never lies across two pieces.
- *Shared*: the page table gets the file's own page, as now; the address comes from the lookup instead of
  `data + offset`. Two pages next to each other in the mapping may be far apart in memory. Nothing relied on that.
- *Private*, file of its own memory: touching copies the one page, as now (one copy of at most 4 KB, inside a piece).
- *Private*, image file: borrowed in place, as now.
- *When a piece moves or goes* (the last piece grows by moving; truncate frees pieces): the file goes on the `moved`
  list that exists today, and every shared mapping of it forgets its pages before any program runs again, then
  faults them back in. Full pieces never move, so a big mapped file that grows at its end disturbs at most the
  mapping's last 2 MB; first step: forget the whole mapping as today, which is right and only slower.

**Growing and shrinking.** Growing allocates the pieces it needs, zeroed, before it changes the size; if one cannot
be had, those taken are given back and the call fails with ENOSPC as today, with nothing changed. Shrinking frees
whole pieces past the new end and zeroes the rest of the last. The room a file counts against the disk's limit is the
sum of its pieces, as `cap` is now.

**No holes, at first.** `truncate -s 1G` takes its memory at once, as today. Pieces would allow a piece that is
nothing until written (a shared mapping of one is the hard part). Not in this step.

## The keep drive

**No change to the format.** A file's record in format 2 already lists runs of drive blocks in the file's order,
and nothing says how many. Piece *i* of a file is blocks *i*·512 to (*i*+1)·512 of that order. So a save that
rewrites only some pieces writes a record whose runs are: the old runs for the untouched pieces (cut where a run
crosses a border), new runs for the written ones. An older kernel reads such a drive as it reads any: no feature bit.

**Which pieces to write.** Today a file has one version stamp, and a changed file is written whole. Files with more
than one piece get a stamp per piece (in a map, like the pieces themselves): a write stamps the pieces it touches, a
resize the pieces it adds and the last one, a writable shared mapping the pieces it covers (nothing tells the kernel
which pages were written, as today). The save compares per piece against what it wrote last time. A 200 MB file
with 4 KB appended costs one piece, 2 MB or less, and the table.

**Power cuts** work as now and for the same reason: new pieces go to free blocks, the blocks of the pieces they
replace stay with the save before until the save after, and the root names one save or the other. A file's blocks
are then partly shared between the two saves; the block map is already per block (a file that did not change is
shared whole today).

**The checksum.** A record has one sum over the whole file, made in steps of 256 KB that feed into each other, so
the sum of a file cannot be put together from sums of its pieces. Central measured summing 256 MB again: 65 ms on
a laptop at 1.3 GHz. So: no sums per piece, no feature bit. And it can be nearly free: 2 MB is eight whole steps, so
the running sum at each border can be kept beside the piece; a change in piece *i* sums again from *i* on, an
append only the last piece.

**A missed stamp is worse than it was** (Central). A write the save does not notice leaves an old piece under a
new sum of the whole file, and the next start leaves the file out as damaged. So a piece under a writable shared
mapping is written at every save for as long as the mapping stands; and a test switch makes each save read back
every piece it did *not* write and compare it with memory. The whole suite runs with that switch once.

**Runs are joined** where pieces lie next to each other on the drive, so that a 256 MB file does not always cost
128 runs in the table.

**Two rows of borders.** Saving and loading walk the drive's runs and the file's pieces at once; each request to the
drive ends at whichever border comes first (`k2_file`, built already for whole files).

**Loading** reads each piece from its part of the runs. A damaged file is left out whole, as now.

**Format 1** writes every file whole at every save anyway; it only has to walk the pieces.

## The places that changed

`disk_reserve`, `disk_resize`, `disk_write`, `disk_put`, `disk_reap`; reading; `touch` (three places) and the copy of
an image file on first write; the loaders (`elf_sane`, `load_elf`, `elf_needs`, the `#!` reader in `execve` and
`script_args`); the services' reading of their own file, the log's cut to 1 MB (which copies from one file into
another: a stretch at a time) and `svc_note`; `cat` at the prompt; `data_sum`, both saves and both loads of the keep
drive. `grep '\.data'` now shows the lookup (`byte_at`), taking and giving back pieces, and nothing else.

## Tests it needs

- The old ones, unchanged, with the piece size set to 8 KB by a test switch, so that every file in the suite is in
  many pieces: borders are where the mistakes will be.
- A random test against Linux as for links: writes, reads, truncates and mappings (shared and private) over
  positions around borders, every answer folded into one number.
- `hostile bigfile` again: a file may now fill the disk's whole limit, not half of it.
- Keep drive: the model with a big file in it; a power cut at every write of a save that rewrites one piece of
  many; the hostile tables unchanged (the format is); how much a 4 KB append to a 200 MB file writes.
- Memory cut into small holes (many small files, every second one removed): a 100 MB file must still be written.

## As built: memory

- **Pieces of 2 MB** (`PIECE` in `fs.blood`); `byte_at` and `to_border` are the one way in; `file_get`, `file_set`,
  `file_zero`, `file_peek`, `file_text` are loops over them. A file's first piece is `data`; the rest are in `rows`,
  found through `row`; `cap` is the room of all pieces together. A file of one piece is in neither.
- **Growing**: up to 2 MB as before (in place if it can, else double and move). Beyond: full pieces are taken new
  and never move; the last piece grows in place or moves, and doubles like a small file so that appending moves it a
  few times per 2 MB. A file set to its size at once takes exactly that. If a piece cannot be had, the ones just
  taken go back and nothing has changed.
- **Shrinking** gives whole pieces back. Every move or loss of a piece puts the file on `moved`.
- **Memory out of reach** (Central measured it): a program that gives back every second page of its memory leaves
  holes of one page; 2 MB pieces fit there as little as 64 KB ones would (54 MB against 214 MB for single pages).
  Smaller pieces would not help; that memory stays out of reach for files.
- **A futex in a shared file mapping** is known by file and position now, not by its page in memory, so a sleeper
  is still found after the file's bytes have moved.
- **The test switch** `pieces=8k` on the kernel's command line makes pieces 8 KB. A step of the keep drive's sum
  (256 KB) then lies across borders, and is gathered in the keep's buffer first; with 2 MB pieces it never does.
  `PIECES=8k ./test.py` runs every part that way.
- **Measured**: `hostile behind` (a file at 55% of the room, another file made right behind it, then the first
  grown to 90%): the kernel before stops at 82 of 132 MB on a 300 MB machine and 152 of 227 MB on 512 MB; now it
  gets there on both. `pieces rand` (writes, reads, cuts, shared and private mappings around the borders of 8 KB
  and 2 MB) gives Linux's number for seeds 1 to 3, with both piece sizes.

## As built: the keep drive, piece by piece

- **A stamp per piece** (`pstamps` beside `rows` in `fs.blood`; `stamp_part`): a write stamps the pieces it touches,
  a resize those between the old end and the new, a writable shared mapping the pieces under it at every save for
  as long as it stands, and once more when it is unmapped, when its process ends, or when it is made read-only. A
  piece that only moved keeps its stamp. A file of one piece has the file's stamp, as before.
- **The save** (`k2_try`): for a file of more than one piece, `k2_changed` says which pieces the drive does not hold
  (another stamp, or another number of blocks than at the last save or the load). Those get fresh blocks and are
  written; the others keep their blocks (`runs_part` cuts them out of the old runs). Runs that meet are joined
  (`runs_join`). Nothing counts as written until the root is on the drive: a save that fails, or does not fit,
  leaves every stamp as it was.
- **The sum**: `k2_sum` keeps the running sum after each full piece and starts again at the first changed piece.
  Only where a piece is a whole number of 256 KB steps; with the 8 KB pieces of the tests the whole file is summed.
- **No change to the format**: the kernel of `642b04e` reads a drive written this way.
- **The read-back switch**: `keepcheck` on the command line. After every save, everything the save did *not* write
  is read from the drive and compared with memory, piece by piece, and every file's checksum is made again from
  the whole file and compared with the one the save wrote. A difference stops all saving ("keepcheck: the
  drive does not hold piece 2 of /root/kp/big as memory has it"). Tried with a mistake put in on purpose (a write
  that stamps only its first piece): caught at the first sync. `KEEPCHECK=1 ./test.py` runs every part with it.
- **Measured** (plain QEMU, a 200 MB file, 4 KB appended, `fsync`): before 317 ms and 204,812 KB written; now 5 ms
  and 12 KB. A few bytes changed in the middle: one piece, 2,056 KB with the table.
- Tests (`programs/kp.c`, KEEP2): the numbers above on 20 MB; random changes of every kind with the switch on, with
  both piece sizes, whole after a restart; a power cut at every write of a save of one piece of four; nine pieces at
  once on a drive with room for two, refused whole, and right afterwards.
- `programs/kr.c`: random work on four files at once (renames, removals, copies, mappings of every kind). Every call is
  a state; after a restart or a pulled plug `kr check` does the work again in memory and says which state is there.
- The first format still writes everything.

## As built: which pages of a mapping were written

A save used to count every piece under a writable shared mapping as changed, because nothing said which pages had
been written: a program with 100 MB mapped paid 100 MB at every save. The processor does say: it sets a bit (bit 6)
in a page's table entry when the page is written through it.

- **At a save**, and only then or when entries are about to go, `scan_mapped` looks at the entries of every shared
  file mapping in every process (`written_pages`), notes the pages with the bit, clears it, flushes the processor's
  memory of the tables (all of it, once, also when the mapping is another process's), and stamps the pieces those
  pages are in. Nothing else under the mapping is stamped.
- **Where an entry is thrown away, the look comes first**: a piece that moved or went (`fix_moved`), memory given
  back with `madvise`, unmapping, mapping over, `mprotect`, and the end of a process (`wrote_mapped`, which now
  looks at the bits of the mapping that goes instead of counting all of it).
- **`mprotect` writes the entries anew also when the mapping stays writable**, so the look comes first whatever the new
  rights are. (Before that, a write followed by `mprotect(READ | WRITE)` was lost at the next restart, with `fsync` saying 0.)
- **`fork`** copies entries, bits included; every table is looked at, so a page counts at worst twice.
- **A save that fails** has cleared the bits. The stamps were set before it began and are compared with what the
  drive holds, which changes only when a save is on the drive: the pieces still count as changed.
- **The kernel's own writes into a mapping** (`read` into a mapped buffer) go through the program's addresses, so
  the processor sets the bit for them too.
- **Measured** (plain QEMU): a small file synced while 100 MB of another are mapped writable: 146 ms before, 16 ms
  now; 40 ms when one byte was written through the mapping (one piece). The program's end then writes 8 KB, not
  100 MB.
- **The switch looks when nothing is said to have changed.** A missed write leaves the count of changes as it was, and
  then there was no save and nothing was compared. With `keepcheck` such a sync now compares every file with the drive
  (`k2_look`; it writes nothing), and the sync that finds something fails with EIO itself. `kr` now calls `mprotect` and `madvise` on the mapping that stays, after writing.
- **A mistake put in on purpose** (every second written page not noted): `kp rand` with `keepcheck` stops at a
  sync with "the drive does not hold piece 0 of /root/kp/big as memory has it", with both piece sizes.
