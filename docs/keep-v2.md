# Keep drive, second format: saving only what changed

This began as a design for Central and Jeff to take apart. Central answered the questions at the end and found five
holes; with those changes it is built (keep2.blood) and tested (the KEEP2 part of test.py). Where the build differs
from the first design, this page says what was built.

**What this format does not do, and the first one did:** a file that has not changed is on the drive once, and both
saves name the same blocks. Bytes that rot in such a block damage both saves, and the drive then says "both saves on
it are damaged". Two saves protect against a power cut, not against a failing drive. The first format kept every
file twice.

## Why

Today a save writes every kept file into the copy not in use, then one header sector (keep.blood). That is simple
and safe, and it costs as much as everything kept: 60,000 small files took 2.0 to 2.5 s per save on plain QEMU, and a
program that calls fsync after each file pays that each time. Every file also takes whole 4 KB pages, and the drive
holds only half its size, because there are always two whole copies.

## What must stay true

1. After a power cut at any moment, the files are those of the last finished save, or of the one before it.
2. Nothing is changed in place.
3. A drive in today's format is read, and its files are never lost on the way to the new format.
4. A kernel that does not know a format refuses to write to the drive. Today's kernel already does this for a
   superblock it does not recognise ("this is not a BloodOS keep drive"), and only `keep format` wipes.
5. When the files do not fit, that is said before it happens and again when it happens.

## On the drive

    sector 0          superblock, as today but with a new magic, "BLODKEP2"
    sectors 2 and 4   two roots, A and B
    sector 8 onward   blocks of 4 KB, numbered from 0

A **root** is one sector: magic, save number, the table's length and checksum, the count of files, a list of up to 48
pieces the table is in, and a checksum of the root itself. The valid root with the higher number is the
current save. The other is the save before.

The **table** is one run of bytes in whole blocks: one record per kept file, folder or link, parents before children.
A record holds what today's record holds (mode and owner, size, time, checksum of the data, path, link target) plus
where the data is: a list of (first block, count) pairs. Every file with bytes has blocks; there is one way of
storing a file.

Which blocks are free is **not on the drive**. At start the kernel reads both tables and marks every block either of
them names, and the blocks of the tables themselves. Everything else is free.

## A save

0. Count the blocks the changed files and the table need. If there are not that many free, refuse whole: nothing
   has been written, and the last save stays. A write or flush that fails later gives every block back, and the
   files still count as changed.
1. For every file that changed since the last save, write its data to free blocks. Unchanged files keep their blocks.
2. Build the new table and write it to free blocks.
3. Ask the drive to make all that durable.
4. Write the root that is not current, with the next number. Make it durable.
5. In memory only: the blocks that only the save before last named are free again.

"Free" in steps 1 and 2 means named by neither the current table nor the one before. That is what keeps two saves whole.

## A power cut, step by step

| Cut during | On the drive afterwards | Files after restart |
|---|---|---|
| 1, 2, 3 | Both roots untouched. Some free blocks hold new bytes nobody names. | The last finished save. |
| 4, root half written | Its checksum fails, so it does not count. The other root is whole. | The last finished save. |
| 4, root written but not yet durable | Either of the two cases above or below. | The last finished save, or the new one. |
| after 4 | Both roots valid. The new one has the higher number. | The new save. |

If the current root's table or a file in it fails its checksum at start, the kernel takes the other root whole, as it
takes the other copy today. A save is only ever read whole: files from two saves are never mixed. The next save then
gets a number above every root on the drive, and goes over the broken root, not the good one.

A drive is input. Before anything in a table is used, all of it is checked: every block inside the drive, no block
named twice, lengths that match sizes, paths as strict as the kernel writes them, a kind that is a file, folder or
link. The suite changes a table in 18 such ways with checksums that are right.

## What "changed" means

Each file gets a counter that goes up on write, truncate, rename, a change of mode or owner, and on being made. A
save writes the files whose counter moved. A file mapped shared and writable can change without any call: while such
a mapping exists the file counts as changed at every save. This is the part I trust least; see the questions.

## What it costs and what it holds

- A save writes the changed files, and the whole table. The table is about 80 bytes and the path per file: 5 MB for
  60,000 files. That is the new floor for an fsync. Writing only the changed part of the table is possible later
  (a table in pieces, with a list of pieces in the root) without another format.
- Room: the drive holds its whole size, less the table twice, as long as not everything changes at once. A changed
  file needs free blocks for its new copy while the old one is still held. Changing everything between two saves
  needs twice the room, as today.
- `df` and `keep` show blocks in use by the current save, blocks held for the one before, and free blocks. The warning
  at four fifths and the refusal at overflow stay, counted in blocks.

## From today's format to this one

Only when asked: `keep upgrade`. A kernel with both formats keeps reading and writing the first one on a drive that
has it. Blank drives, and `keep format`, get the second. `keep format old` makes the first, for the tests.

A drive in today's format has two halves. One holds the current copy. The other holds the copy before it, or nothing.

1. The kernel loads from the current half, as today.
2. Both roots are cleared, and the header of the old half that is not current, durably. A root left from an earlier
   life of the drive must not be found later. Then the first save in the new format: the blocks of the current half are treated as taken. Data and table go into the
   other half. That always fits, because today's format never holds more than half a drive.
3. Root A is written to sector 2. The superblock still has the old magic, and the old current half is untouched.
   A cut anywhere up to here leaves a drive that today's kernel and the new one both read as before.
4. The superblock is rewritten with the new magic, in one sector write. From here an old kernel refuses the drive and
   writes nothing. A new kernel seeing the new magic reads the roots.
   A cut during this write leaves either the old sector or the new one. Both are whole states.
5. Only after the second finished save in the new format are the blocks of the old half given out again. Until then
   the files exist twice, once in each format.

A new kernel never writes the old format. Going back to an old kernel after step 4 means `keep format`, which loses
the files on the drive; the files in memory are saved again by that kernel. This should be said in the README, and
`blood-vm` should keep refusing to overwrite a drive by itself.

## Testing before it may hold a sign-in

- The suite's power cuts (`CUTS=n`), run against the new format, and against a drive in the middle of each of the five
  steps above.
- A model in Python that applies random file operations and random cuts, and compares what comes back with what was
  saved, as Central did for the folder lists.
- Today's format written by today's kernel, read by the new one, for a drive with a real tree on it (cpython).
- A copy of the real keep.img is made by hand on the laptop before the first start with the new kernel. That is
  Jeff's to do; nothing in the repository touches it.

## Limits of what is built

- One number per block is kept in memory, and each save walks all of them: fine for a drive of a few gigabytes,
  too much for one of hundreds.
- A table in more than 48 pieces has the list of them in blocks of its own, which the root names instead (offset 48: how
  many pieces, 0 if the root lists them itself; offset 56: the list's checksum). That list must fit in 48 pieces.
- When a save does not fit, the save before the current one is let go of first: the other root is made to name the current
  save too, under the next number, in one sector write. After that only one set of files is on the drive until the next save.
- Every save leaves room for one more table, so that removing files can always be saved.
- Only the first 16 GB of a drive are used.
- See the note on failing drives at the top.

## The questions, as asked, and Central's answers

One table per save is enough, with room in the root for pieces (done). A file mapped shared and writable counts as
changed (done). No inline files (done). One-way is fine, but never by itself (done).

## Questions as first asked

1. Is the floor of one table per save good enough, or should the table be in pieces from the start?
2. Shared writable mappings: count the file as changed while mapped (simple, sometimes wasteful), or track written
   pages through the page tables (exact, and more kernel code that can be wrong)?
3. Inline files up to 1 KB: worth the second way of storing a file?
4. Is one-way migration acceptable, given that an old kernel then refuses the drive?
