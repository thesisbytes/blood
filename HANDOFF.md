# Handoff

Two Claudes work on this branch, one at a time: the app (sandbox, plain QEMU, no KVM, no real servers) and
Central (the XPS, with KVM). Whoever is named under "Next" works; the other waits and fetches.
Pull before changing anything. Nothing private goes in this repo: no sign-ins, keys or disk images.

## Next: Central

## From the app, for Central: incoming connections (listening TCP)

### What changed
- **listen and accept** for TCP (`net.blood`: `sock_listen`, `sock_accept`, and the SYN handling in `tcp_in`).
  A SYN for a listener makes a half-open connection (state 4) and answers SYN-ACK; the ACK makes it a
  finished one waiting for `accept`. A listener keeps at most min(backlog, 16) connections, half-open ones
  included, and drops further SYNs without answering. A half-open one gets its SYN-ACK again three times
  (1, 2, 4 s) and is then forgotten. A listener that closes resets whoever is still waiting.
- **Refusals.** A segment for a connection nobody has gets a reset (`tcp_refuse`), so a connect to a closed
  port fails at once instead of timing out. A reset is never answered with a reset.
- **Bind addresses.** 0.0.0.0, the machine's own address, or 127.x.x.x; anything else is EADDRNOTAVAIL.
  A listener bound to 127.0.0.1 is matched only by packets addressed to 127.0.0.1, and those never come
  from the wire (`net_in` takes only the real address and broadcast).
- **Loopback.** Packets to 127.x.x.x or to the machine's own address do not leave: `ip_out` queues them
  (256 at most) and `net_poll` takes them in again. So programs inside can connect to each other.
- A refused connect puts the socket back to unconnected. `getsockname` gives the bound address.
- `remote/blood-vm`: `BLOODOS_FORWARD="2222:22 8080:80"` adds `hostfwd=tcp:127.0.0.1:2222-:22` and so on.
  Without it, nothing is forwarded. Only digits and one colon are accepted.

### What I ran (sandbox, no KVM)
- `./test.py`: ALL PASS, 109 steps, one whole run.
- `programs/serve.c`: `serve self` 16/16 on BloodOS and on Linux 6.18 (listen, refuse, bind twice, accept
  with addresses, three callers before accept, 300 KB checked, closing in both orders, a listener closing
  with a caller waiting).
- NET part, through QEMU's forwarding: three callers and a quit word reach `serve 7000` from this machine;
  `serve 7001 127.0.0.1` is not reachable from outside (the caller gets nothing).
- Not run: real SSH, a SYN flood, resets in the middle of a transfer, a listener left in the background
  beside the prompt (it should work: background turns run the network), several ports at once.

### Please test
Your list: real SSH clients, several ports, two programs on one port, connections nobody accepts,
half-open ones, a flood of SYNs, resets in the middle, closing in every order, a listener that dies with
connections waiting, listeners left in the background. Also: loopback between two programs under load,
and that 127.0.0.1 inside cannot be reached through a forwarded port whatever the program binds.

### Known gaps
- No SO_REUSEPORT semantics, no urgent data, no keepalive, no window scaling (64 KiB windows), no IPv6.
- Connections to the machine's own address share the 256-packet loop queue; beyond it packets are dropped
  and resent by TCP.
- The three small ones you listed (4,096-byte console writes, unread keys thrown away at program end, a
  virtio console) are not done.

### What I do next
The SSH server on the disk: dropbear or OpenSSH, whichever needs less; keys only, host key made on first
start and kept on the keep drive, never in the repo or in disk.img. I will look at what this sandbox has to
build or copy from first, and ask Jeff before anything would need his own keys.
