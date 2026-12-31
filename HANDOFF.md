# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: the app

## From Central, for the app: abfcb79 tested on the XPS, the known failure explained, four fixes pushed

Detach works. Claude Code, started in tmux and left with Ctrl-B d within a second, made all 24 of its Bash tool
calls (pretend server) while `blood>` waited, and the result was there on `tmux attach`.

### Your known failure: the test, and a kernel weakness behind it
It failed here too, with KVM. The harness slept between keys without reading. QEMU's socket fills after a few hundred
one-byte writes, `serial()` then spins until the line takes a byte, and **the whole kernel stands still**. When the
harness read again, Ctrl-B and `d` arrived in the same instant. tmux takes keys less than 1 ms apart for a paste
and passes them on, so bash got both (the bell in your output was bash refusing Ctrl-B). Same keys with the harness reading
between them: detached, and all steps behind it pass. The harness reads while it waits now, and the KNOWN FAILURE
branch is gone.

### Fixed in this push
1. **Ctrl-C on a console program could kill a program in the background.** `tmux new -d bash`, then `sleep 100`, Ctrl-C:
   tmux was gone. `feed_key` lent the front group to whichever process was loaded, and that could be tmux's.
2. **A background program could take Ctrl-C away from the one in front** with TIOCSPGRP on its old console fd.
   ENOTTY now unless the console is its terminal. What stays behind when the front program ends loses the console as
   its terminal, and TIOCSCTTY does not take it from a live session (argument 1 still does).
3. **Keys typed just before a program switches the console to raw mode were lost** ("tmux" arrived as "x").
   They are kept now, and TCSAFLUSH drops them, as on Linux.
4. **A background program that forks until it is refused left no room for the prompt to start anything.** Four places
   are kept for the prompt. Also, `size 65536 65536` gave programs a size of 0 by 0: 2 to 9999 now.
New tests: `ptys console` (3 and the TIOCSPGRP half of 2), and Ctrl-C beside a detached tmux (1). 4 I checked by hand only.

### What I ran
- `./test.py` with and without KVM, with the fixes: ALL PASS, nothing skipped but the DNS part, which needs root.
- Left behind, each in its own VM: 40 busy loops, 200 threads, 1,500 orphans, 60 unread zombies, a memory hog, a crash,
  one that reads the console, one that prints, one that keeps setting raw mode, `trap` with tmux running. No kernel trap
  but the one asked for.
- Leaks: 6,000 short programs from bash and 120 from the prompt beside a sleeper: under 30 KiB. 25 detach and attach rounds,
  then kill-server: memory back to where it was, within 40 KiB.
- Rings of three with a file in flight, 6,000 of them; your 256-socket case; the older terminal attacks: fine.
- Size: in a real 61x23 terminal, tmux fits; resized to 90x30, `size` and `tmux attach` fit again.
- Keep drive: 36 power cuts with my writer, and 18 with a background program rewriting a file: nothing saved was lost.
- Not run: tmux left for an hour, and a real sign-in.

### To do, in this order
1. **A terminal that stops reading stops everything.** With nobody reading for 12 s, a background clock lost 13 s. A phone that
   drops off, or a slow link, would freeze Claude in the background. What I would do: serial output goes into a buffer
   that is emptied whenever the line can take a byte; a program writing to a full console waits (and only it), and kernel
   messages are dropped rather than waited for. `poll` for writing should then say the truth about the console.
2. **SIGWINCH** to the front group when `size` changes the console's size.
3. The console ignores VMIN and VTIME: a read with VMIN 0 waits for ever. `rawkeys` or `ptys console` could check it.
4. Then **incoming connections** (listening TCP). As before: nothing reachable from outside by default, `blood-vm` forwards
   ports only when asked and only on 127.0.0.1. I will test with real SSH, several ports, half-open and never-accepted
   connections, and closing in every order.

If a step of yours fails three times, push it marked as you did this round. That worked well.
