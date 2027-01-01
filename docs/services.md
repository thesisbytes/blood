# Programs that start by themselves: a design

This began as a design. Central answered its questions and added three points; with those it is built (services.blood)
and tested (the SERVICES parts of test.py). The section "As built" at the end says where the build differs from the
text below, which is left as it was proposed.

The question was: what would it take to run a small web server in BloodOS that is up again by itself after a restart,
the way `start-sshd` is today?

## What is there now

- One special case. When the machine was started with a public key and the disk has `/bin/start-sshd`, the kernel runs
  it before the first prompt (kernel.blood, in `kmain`), also after a trap.
- Programs started at the prompt and sent to the background keep running while `blood>` waits. `ps` and `kill` manage them.
- After a kernel trap every program is gone; files are as of the last save.
- Nothing is reachable from outside unless `blood-vm` was asked to forward a port, and then only on 127.0.0.1 of the
  machine running QEMU.

## What a service needs, and what is missing

| Need | Today | Missing |
|---|---|---|
| Start at boot and after a trap | only sshd | a list of what to start |
| Survive its own crash | no | someone who notices and starts it again |
| Its output kept somewhere | goes to the console | a log file per service |
| Not run as root | users exist, `su`-like programs do not | start as a given user |
| A port below 1024 for a non-root user | refused | the starter binds it, or the rule is relaxed for listed services |
| Reachable from outside | `BLOODOS_FORWARD` | nothing in the kernel; a README line |
| Stop and start by hand | `kill PID` | by name |

## The proposal: one folder, one starter, in the kernel's shell

**`/etc/services/NAME`**, one small text file per service, kept by the keep drive like any file:

    run   /bin/node /root/site/server.js
    user  nobody
    dir   /root/site
    log   /var/log/NAME.log
    again yes

Only `run` is required. `user` defaults to root, `dir` to `/`, `log` to `/var/log/NAME.log`, `again` to yes.

**The kernel starts them**, in `kmain`, after the keep drive is loaded and before the first prompt, in the order of
their names. That is the place sshd starts now, and sshd becomes the first such file: `mkdisk.sh` writes
`/etc/services/sshd` with `run /bin/start-sshd`, and the special case in `kmain` goes away. The condition "only with a
public key" stays inside `start-sshd`, where it already is.

**Why in the kernel and not an init program.** There is no process 1 here: orphans belong to the kernel, and the prompt
is the kernel. A starter written as a Linux program would need the kernel to start it anyway, would be one more thing
that can die, and could not be reached from the `blood>` prompt without a socket protocol. The kernel already knows
when a process ends (`task_exit`) and already starts programs (`spawn`). The list is small and the rules are few.

**When one ends**, the kernel notes the time and the exit status in its log and, if `again` is yes, starts it again:
at once the first time, then after 1, 2, 4 ... up to 60 seconds if it keeps ending within 10 seconds of its start.
A service that ended five times in a minute is marked as failing and shown in red at the prompt, and is still retried
once a minute. It never stops trying by itself, and never spins.

**Output.** Standard output and error go to the log file, opened for appending; standard input is `/dev/null`. The log
is an ordinary file: it is kept, it counts against the disk, and nothing rotates it. The design should say so rather
than grow a log rotator; `truncate -s 0` works.

**User.** The kernel sets the user and group before the program starts, as `setuid` would. A listed service may listen
on a port below 1024 even when it is not root: the file in `/etc/services` is root's to write (the folder is 755,
root's), so listing a service there is root's decision.

**At the prompt**: `services` lists them with state (running with pid and since when, waiting to be started again, failing,
stopped). `service NAME stop`, `start`, `restart`. `stop` is remembered until `start` or the next boot.

**A trap** starts everything again, as a boot does. Services must cope with being killed without warning; that is
already true of anything here.

## What it does not do

- No dependencies or order beyond names. A service that needs another retries until it is there.
- No timers, no socket activation, no resource limits beyond the per-process ones that exist.
- No signal on shutdown beyond what `kill all` sends. `halt` and `reboot` do not wait for services.

## Security, since this makes things start unasked

- Nothing starts that root did not list. The folder and its files must be root's and not writable by others, or the
  kernel refuses the file and says so at the prompt. A hostile file (no `run`, a path that is not there, a line of
  100,000 letters, a user that does not exist) is refused with a line naming it, never a trap.
- A service does not become reachable by being listed. `blood-vm` forwards only the ports it is asked to.
- The keep drive holds these files, so a drive from somewhere else brings its services with it. That is the same trust
  as the sign-in already on it, but worth a line in the README: do not start BloodOS on a keep drive you do not trust.

## Tests it would need

- A service that prints a line and sleeps: up at boot, up after `trap`, up after `trap memory`, up after a power cut.
- One that exits at once: started again with growing pauses, marked failing, the prompt still answers.
- `user nobody` on port 80: listens, and cannot read `/root`.
- Each hostile file above.
- The sshd steps of the suite, unchanged, now through `/etc/services/sshd`.

## Questions

1. Is the kernel the right place, or should a small init program be the one thing the kernel starts?
2. Should a failing service stop being retried after some time, to keep the log small?
3. Is "a listed service may take a low port" acceptable, or should the kernel bind the port and hand it over?
4. Should `halt` and `reboot` send SIGTERM and wait a few seconds first?

## From inside: /proc/services

The prompt's `services` and `service` are the kernel's own. Someone signed in over ssh has a shell, not the prompt.
For them there is one file, root's alone:

- Opened for reading, `/proc/services` is the list, as `services` prints it.
- Opened for reading and writing, one line written to it, `NAME stop`, `NAME start` or `NAME restart`, is carried out
  at once, and the answer the prompt would have given can be read from the same open file. An empty line gives the list.
- The line is at most 256 bytes of plain text; anything else is EINVAL. Not root: EACCES at open, and again at every
  write, so an open file handed to a process that gave up root is of no use to it.
- `/bin/services` and `/bin/service` are two small shell scripts over this file. Same words, same answers.

A service may ask for itself to be stopped: the answer comes back, and it is ended like any other.

## As built

Central's answers: the kernel is the right place; keep retrying once a minute and say "failing" once; no low ports
for listed services in general, only the one named on a `port` line; `halt` and `reboot` send SIGTERM, wait up to five
seconds, then save whether or not everybody ended.

What differs from the proposal above:

- **No `log` line.** The log is always `/var/log/NAME.log`. The kernel opens it as root, so where it is must not be
  something a file can choose. `/var` and `/var/log` must be real folders of root's that nobody else can write, and
  the log a plain file of root's; otherwise the service is refused. A link somebody put there is never followed.
- **The log has a limit.** Every write to it goes through the kernel's own rule: at its end, and at 1 MB it is copied to
  `NAME.log.1` and started over. It is never longer, also after one write of 200 MB.
- **What a service starts belongs to it**, children and their children. `stop` and `restart` send all of them SIGTERM and after
  5 seconds SIGKILL. When a service with `again yes` ends, what it left is ended too, before the next one starts: it would
  hold the port. So such a service stays in front; one that leaves its work to others says `again no`.
  Root taking a terminal of its own (somebody signing in through sshd) belongs to no service any more: stopping sshd
  leaves who is in alone.
- **The file is read again at every start**, so a new or changed one needs no restart of the machine: `service NAME start`.
- **`port N`** lets a service that is not root listen on exactly that one port below 1024. Its children inherit that.
- **`user`** is root, nobody or sshd: the three names the system knows.
- **A way in.** After two traps in a row that each came within a minute of the kernel starting, no service is
  started, and the prompt says so. `noservices` on the kernel's command line does the same. `service NAME start` still works.
- **sshd** is `/etc/services/sshd` with `run /bin/start-sshd` and `again no`: once, before the first prompt. A service
  with `again no` is given up to 30 seconds before the first prompt appears.
- A file is refused, with a reason shown at start and in `services`, if: its name has anything but small letters,
  digits, `-` and `_`; it is not a plain file of root's alone to write; it is empty or over 4,096 bytes; a line is over
  512 letters; it holds bytes that are not plain text; it has more than 32 lines; a line it does not know; no `run`; a
  program that is not there. At most 64 files are read.
- **`memory 200M`** (K, M or G; 1M to 64G): the most memory of their own that all processes of the service may have
  together. Asking for more (mmap of usable memory, brk) is ENOMEM, and a page that would go past it is not handed
  out, so the program faults there. Counted through the page tables at most every 50 ms and kept up in between.
  Pages borrowed from the disk image or shared with a file do not count.
  A copy of a process (fork) counts in full, so a program that forks needs room for two of itself; past the limit fork is
  ENOMEM. Shared memory with no file counts for the service that asked for it. Before anybody is told no, it is counted
  afresh, so memory given back is free again at once. The first no of each run is said in the service's log.
  Not counted: files it writes (they are in memory too, up to the disk's own limit) and the kernel's page tables.
- **`every 30m`** (s, m, h or d; 1s to 30d) or **`at 04:10`** (UTC, every day) makes it a service that runs at times.
  It is not started at the machine's start, and not started again when it ends; its next time does that. `every`
  counts from the machine's start. When its time comes and its last run is still going, a line in its log says so
  and that time is left out: never two at once. `service NAME start` runs it now.
- **`cpu 20%`** (1% to 100%): the most of the processor that all processes of the service may have together.
  Children count, as for memory.
  - *How.* Time goes in windows of a tenth of a second. In each, the service's processes may run for their share of
    it (20%: 20 ms); then none of them is picked until the next window. What they took beyond that (a system call
    is not cut short, and the timer ticks once a millisecond) stays on them and is paid off by the windows after,
    so over any longer time the share holds. Measured: 20.2% and 10.0% over eight seconds, for one process at 20% and
    three at 10%.
  - *What counts*: everything from the moment one of its threads is picked until the kernel is done with it: its own
    code and the system calls made for it, also the look the kernel takes at a call that is still waiting. So a
    service that only waits shows a little time too.
  - *What is nobody's*: what the scheduler does between two picks (timers, the network, looking for the next thread)
    is booked to no one. A service that makes very cheap system calls in a loop causes more of it than its share
    shows: Central measured 31% of the machine for `getppid` in a loop at `cpu 20%`, 37% for two processes that
    only yield. Booking it to whoever ran last would book other people's work to them too, so it is left.
  - *The others lose nothing.* The time the service may not have goes to whoever else can run. Three seconds of
    computing in front took 3.3 s alone and 4.8 s beside four limited processes (30% together); without the
    limits it would have been a fifth of the processor and fifteen seconds.
  - *An idle machine gives no more.* A limit is a limit: with nothing else to do the processor sleeps for the rest
    of the window. That was the choice to make; the other one (use what is free) makes a service's speed depend on
    what else happens to run, and a limit is most often there to keep a machine cool and quiet.
  - *Signals* are looked at whether or not the service may run: one that ends a process ends it at once. A handler
    runs when the process next does, at most a window later (a timer ten times a second was heard ten times a second
    at 20%).
  - *Stopping is not slower.* From `service NAME stop` (or restart, halt, reboot), asked from outside the service, until its processes are gone the
    limit does not hold, so the five seconds it has to end by itself are worth five seconds. A burner that
    computes for a second when told to end was gone in the same time with and without a limit. A service that asks for
    its own restart, or that ends and leaves children behind, stays under the limit, and its next run pays what is owed.
  - `services` shows the processor time of the current run, the share over the last second, and the limit:
    `hog: running, pid 102, for 16 s; processor 3.26 s, now 19.9% of its 20%`. It shows the first two for every
    running service, limited or not.
  - `cpu 100%` is no limit. One processor is all there is, so there is no more than 100%.
- For programs: `clock_gettime` with `CLOCK_PROCESS_CPUTIME_ID` or `CLOCK_THREAD_CPUTIME_ID` gives the time the
  processor worked for the process, system calls included, as on Linux (both give the process's).
- Not built: times in anything but UTC; catching up on times missed while the machine was off.
