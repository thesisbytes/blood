# fork without copying

What is built, and who owns the count. (Asked for by Central: say this first, then the code.)

## Before

fork copied every page the parent owned, at once. A shell that forks to run `ls` paid for its whole memory each
time, and a service near its memory limit could not start a helper.

## Now

fork copies the page tables and no pages. Every page the parent owns is shared with the child, read-only on both
sides, and copied at the first write by whoever writes first.

**The count.** One number per page of memory, in clot.c (`pg_refs`, beside `pg_map`): how many *other* address spaces
hold this page besides one. 0 means one holder. It belongs to the page, not to any process, and only three things
change it:

| Where | What |
|---|---|
| `copy_tables` (fork), procs.blood | a page the parent owns gets one more holder: count + 1 (`Hw.page_share`) |
| `touch`, linux.blood, on a write to a shared page | the writer takes a copy and lets go of the shared one: count - 1 (`Hw.page_drop`) |
| wherever an address space gives up a page it owns: `sweep` (munmap, exit, exec), `drop_tables` | `Hw.page_drop`: count - 1, or the page is freed if the count was 0 |

Nothing else frees a page a program owns. `Hw.free` is for the kernel's own pages.

**In a page table entry** a shared page is marked `COW` (bit 10) next to `OWNED`, and is never writable while so
marked, whatever its mapping allows. The three places that set an entry's rights from a mapping's (`touch`, `sweep`
for mprotect, fork) keep that.

**A write to a shared page** (a fault, or the kernel about to write into a program's memory: `ready` asks `touch`):
- count 0: the others are gone. The mark comes off and the page is the writer's alone. No copy.
- otherwise: a new page, the bytes copied, the count of the old one down by one, the new page mapped writable.
- no memory for the copy, or a service at its memory limit: the write fails as a fault, as any page that cannot be
  had. The other holders are untouched.

**A read** leaves a shared page shared.

## The cases Central named

- **fork of a fork**: the grandchild's fork adds one more holder to pages already shared; counts just grow.
- **a system call writing into a shared page**: `ready(.., write)` sees the entry is not writable and calls `touch`,
  which copies first. The kernel never writes through a shared entry.
- **the child's thread id** (CLONE_CHILD_SETTID) was written straight into the child's copy of that page. There is no
  copy any more, so that one page is un-shared for the child first.
- **mprotect**: changes rights but never makes a shared page writable; the next write faults and copies.
- **mremap**: moves entries with their marks; the count is the page's and does not move.
- **both sides writing**: the first writer copies (count 1 -> 0), the second finds count 0 and keeps the page.
- **out of memory at the copy**: above.
- **a trap**: all programs are gone; the counts are set to 0 with the page map.

## The `memory` limit of a service

A shared page counts as one page divided among its holders: two holders, half each. A service that forks a helper
does not pay twice for what they share; what either of them writes to is then its own and counts whole. fork itself
is no longer refused for memory; the copy at the first write is.

## Not done

- Pages shared with a file or the disk image were never copied at fork and are not counted here.
- A page is not shared again once copied, even if both copies end up equal.
