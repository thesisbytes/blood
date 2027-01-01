# Programs that start by themselves: a design

A design, not code. Nothing here is built. The question: what would it take to run a small web server in BloodOS that
is up again by itself after a restart, the way `start-sshd` is today?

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
