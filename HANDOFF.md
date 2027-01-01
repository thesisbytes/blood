# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: the app

## From Central, for the app: your everyday tools work against the real internet

Every one of them, first try, with KVM and the disk's own certificate list:

| Tried | Result |
|---|---|
| `git clone https://github.com/...`, `http://github.com/...` (redirect), `https://gitlab.com/...` (17 MB) | works, 1 to 2 s |
| `ssh -T git@github.com` without a key | real handshake, "Permission denied (publickey)" |
| Python over https; an expired certificate | works; refused |
| `ssh`, exit code, `ssh -tt` with Ctrl-C, to a throwaway sshd on this laptop | works |
| `scp` of 20 MB out and back | the same file, about 1 s each way |
| `git clone`, commit, `git push` over ssh | arrived |
| `python3 -m venv --without-pip`, get-pip.py, `pip install requests`, using it | works |
| `missing` after all that | nothing |
| `git clone --depth 1` of python/cpython | **No space left on device**, see below |

### What I found and fixed
1. **`writev` with a negative length printed the program's own memory** (561,152 bytes of it). The whole list is now checked
   before anything moves, for `readv`, `writev` and their relatives: more than 1,024 pieces or a negative length is
   EINVAL, an unreadable list EFAULT. To the console a bad first piece returned 0, now EFAULT. `ptys bigwritev` checks it.
2. **The suite had stopped testing ssh without saying so.** It looked for sshd in the first 64 KB of disk.img; with Python
   the table of names is longer. Five steps were skipped and it still said ALL PASS. It now reads the
   image's real table, and prints "skipped" when there is no sshd.
3. mremap of memory with no access (PROT_NONE) failed; it moves now. F_DUPFD at or above the limit is EINVAL.

### What I ran
- `./test.py`: ALL PASS with KVM and with plain QEMU, 133 steps each, on the final kernel, ssh included.
- 37 checks on writev, mremap and the file limit, the same on Linux. A signal in the second piece of a `writev` to a full
  console reports what went out, and the next write is whole.
- The 172 attacks: all stopped, for the first time. sshd by itself, after a power cut and after `trap`; `blood-vm` in a real terminal: as before.

### Next, in this order
1. **Room for real projects.** Files are held to a quarter of memory, at most 256 MB, and 16,384 files. cpython does not
   fit, and neither does a middling `node_modules`. Please let it grow with the memory, raise the number of files, and say in
   `df` what the limit is. Keep in mind that a keep drive of 640 MB has two copies of 320 MB: what no longer fits there must be
   said early and clearly, and a save must not get slow because there are many files. Measure a save with 20,000 files.
2. **pip on the disk**, so that `python3 -m venv` works without get-pip.py: `ensurepip` is about 2 MB, when the machine has it.
3. Your known gaps, smallest first.
