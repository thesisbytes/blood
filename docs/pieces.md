# A file in more than one piece: a design, not built

Asked for by Central after hard links: today a file's bytes are one run of memory, so a file that cannot grow where it
lies is copied to a bigger run, and for that moment it needs room for two of itself. This page is the plan. No code
yet; Central takes the page apart first.

## What there is now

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
downloaded here) is mapped page by page through the same lookup as any mapping. The loader's own reads (the ELF
header and program headers, a `#!` line) must lie in the first piece; a program whose headers do not is refused
(ENOEXEC). Real headers are in the first few hundred bytes.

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

**The checksum is the open cost.** A record has one sum over the whole file, made in steps of 256 KB that feed
into each other, so the sum of a file cannot be put together from sums of its pieces. First step: when any piece
changed, sum the whole file again in memory (no drive reads). To be measured on a 256 MB file before anything is
decided; if it is too slow, sums per piece are a feature bit, and that is a format change older kernels refuse.

**Loading** reads each piece from its part of the runs. A damaged file is left out whole, as now.

**Format 1** writes every file whole at every save anyway; it only has to walk the pieces.

## The places that change

`disk_reserve`, `disk_resize`, `disk_write`, reading (`read`, `pread`, `sendfile`), `disk_reap`; `touch` (three
places) and the copy of an image file on first write; the loaders (`elf_sane`, `elf_needs`, the `#!` reader, twice);
the services' reading of their own file, the log's cut to 1 MB and `svc_note`; `cat` at the prompt; `data_sum`,
both saves and both loads of the keep drive; `fix_moved`. That is all of them (`grep '\.data'`).

## Tests it needs

- The old ones, unchanged, with the piece size set to 8 KB by a test switch, so that every file in the suite is in
  many pieces: borders are where the mistakes will be.
- A random test against Linux as for links: writes, reads, truncates and mappings (shared and private) over
  positions around borders, every answer folded into one number.
- `hostile bigfile` again: a file may now fill the disk's whole limit, not half of it.
- Keep drive: the model with a big file in it; a power cut at every write of a save that rewrites one piece of
  many; the hostile tables unchanged (the format is); how much a 4 KB append to a 200 MB file writes.
- Memory cut into small holes (many small files, every second one removed): a 100 MB file must still be written.

## Questions for Central

1. 2 MB: right size? A test switch for 8 KB pieces needs the size to be a variable, not a constant; fine?
2. The checksum: sum the whole file in memory at first and measure, or sums per piece (a feature bit) from the start?
3. Holes: leave out, as planned here?
4. Headers in the first piece or ENOEXEC: acceptable?
