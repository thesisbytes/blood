#!/usr/bin/env python3
"""Boots BloodOS in QEMU three ways (BIOS, UEFI, with a disk of Linux programs), types at the shell, checks the answers."""
import shutil, struct, re, subprocess, sys, time, os, socket, tempfile
PROMPT = b"blood> \x1b[0m"
# A sign-in code the length of a real one, pasted with the markers a terminal wraps a paste in.
PASTE = b"abcDEF0123456789-_" * 12
# ACCEL=kvm ./test.py runs everything with hardware acceleration instead of plain emulation.
ACCEL = ["-accel", "kvm", "-cpu", "host"] if os.environ.get("ACCEL") == "kvm" else ["-cpu", "max"]

def boot(name, args, mem, steps, shots=None, keyboard=False):
    if os.environ.get("ONLY", name) != name: return True    # ONLY=LINUX ./test.py runs one part (KEEP always runs)
    print(name)
    d = tempfile.mkdtemp(); s = d + "/ser"; m = d + "/mon"
    p = subprocess.Popen(["qemu-system-x86_64", *ACCEL, "-m", mem, "-display", "none", "-no-reboot",
                          "-serial", f"unix:{s},server=on,wait=off", "-monitor", f"unix:{m},server=on,wait=off"] + args, stderr=subprocess.DEVNULL)
    def conn(path):
        for _ in range(100):
            try: c = socket.socket(socket.AF_UNIX); c.connect(path); return c
            except OSError: time.sleep(.1)
        sys.exit("qemu did not start")
    c = conn(s); mon = conn(m); c.settimeout(.2); buf = b""
    def wait(want, secs):
        nonlocal buf; end = time.time() + secs
        while time.time() < end:
            try: buf += c.recv(65536)
            except socket.timeout: pass
            i = buf.find(want)
            if i >= 0: buf = buf[i + len(want):]; return True
        print("  FAIL waiting for", want, "\n  last output:", buf[-600:].decode("latin1")); return False
    def shot(n):
        if shots: time.sleep(.6); mon.sendall(f"screendump {shots}-{name}-{n}.ppm\n".encode()); time.sleep(.8)
    ok = wait(PROMPT, 120); shot("boot")
    for line, want, *more in steps:
        if not ok: break
        time.sleep(.2)
        for i, ch in enumerate(line.encode() + b"\r"):
            c.settimeout(30); c.sendall(bytes([ch])); c.settimeout(.2); time.sleep(.003)    # a busy machine takes its time
            if i % 200 == 199:    # a long line: keep reading its echo, or the echo backs up and the typing with it
                try: buf += c.recv(65536)
                except socket.timeout: pass
        if more and callable(more[0]):    # wait for it to be ready, let the function work on it from outside, then expect the end
            ok = wait(more[1], 60) and more[0](c); ok = ok and wait(want, 30) and wait(PROMPT, 30)
            print("  ", "ok  " if ok else "FAIL", line, "(tried from outside)"); continue
        if more and isinstance(more[0], bytes):    # wait for it to be ready, then send these bytes in one burst, as a paste does
            buf = b""    # the ready text must come from this program, not be left over from an earlier one
            for again in more[2:]:    # typed when each of the earlier texts shows, the rest below
                ok = ok and wait(again, 60); time.sleep(.3); c.sendall(more[0])
            ok = ok and wait(more[1], 60); time.sleep(.3)
            for part in more[0].split(b"\xff"):    # \xff marks a pause: keys typed, not pasted
                c.sendall(part); end = time.time() + .6
                while time.time() < end:    # keep reading: a full line stops the kernel, and then all the keys arrive at once
                    try: buf += c.recv(65536)
                    except socket.timeout: pass
            ok = ok and wait(want, 30) and wait(PROMPT, 30)
            print("  ", "ok  " if ok else "FAIL", line, "(typed keys)" if b"\xff" in more[0] else "(pasted burst)"); continue
        if more:    # let it run, then press Ctrl-C
            ok = wait(want, 120); time.sleep(more[0]); c.sendall(b"\x03"); t0 = time.time()
            ok = ok and wait(b"^C", 10) and wait(PROMPT, 10)
            print("  ", "ok  " if ok else "FAIL", f"{line}, stopped by Ctrl-C in {time.time() - t0:.1f}s"); continue
        ok = wait(want, 120) and wait(PROMPT, 120)
        print("  ", "ok  " if ok else "FAIL", line)
        if line in ("cpu", "trap", "claude --version"): shot(line.split()[0])
    if ok and keyboard:   # the real PS/2 keyboard path, through the QEMU monitor
        time.sleep(.5)
        for k in ["e", "c", "h", "o", "spc", "shift-h", "i", "shift-1", "ret"]: mon.sendall(f"sendkey {k}\n".encode()); time.sleep(.15)
        ok = wait(b"\nHi!\r\n", 5); print("  ", "ok  " if ok else "FAIL", "PS/2 keyboard")
    p.kill(); p.wait(); return ok

shots = sys.argv[1] if len(sys.argv) > 1 else None
shell = [("selftest", b"SELFTEST PASS"), ("write note.txt it lives", b""), ("cat note.txt", b"it lives\r\n"), ("ls", b"note.txt"),
         ("primes 1000000", b"78498 primes"), ("cpu", b"MHz"), ("trap", b"clotted, and restarted"), ("selftest", b"SELFTEST PASS")]
good = boot("BIOS", ["-cdrom", "build/bloodos.iso"], "512", shell, shots, keyboard=True)
good &= boot("UEFI", ["-cdrom", "build/bloodos.iso", "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd"], "512", shell, shots, keyboard=True)

# Linux programs: two small ones built here, then whatever mkdisk.sh put on disk.img.
os.makedirs("build/t", exist_ok=True); specs = []
for prog in ("hello", "threads", "hostile", "files", "flood", "events", "fetch", "rawkeys", "signals", "procs", "procs2", "keeps", "ptys", "serve", "users"):
    for flags in (["-static"], []):
        if subprocess.run(["cc", "-O2", *flags, f"programs/{prog}.c", "-o", f"build/t/{prog}", "-lpthread", "-lm"], capture_output=True).returncode == 0:
            specs.append(f"/bin/{prog}=build/t/{prog}"); break
if len(specs) == 15:
    subprocess.run(["./mkimage.py", "build/test-disk.img", *specs, "/bin/sync=@hello"], check=True, stdout=subprocess.DEVNULL)
    good &= boot("LINUX", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img"], "512",
                 [("hello", b"hello from a Linux program! kernel=Linux"), ("size", b"size: "), ("sync", b"sync: there is no keep drive"), ("missing", b"system call"), ("threads", b"counter=1200000 (want 1200000) joined=15"), ("events", b"events: all good"),
                  ("hostile", b"hostile: 40/40 refused"), ("hostile jump", b"crashed: fault 14"),
                  ("signals", b"signals: all good"), ("hostile badhandler", b"crashed: fault 13"), ("hostile badstack", b"stack is not writable"),
                  ("hostile forged", b"forged frame survived with clean flags"), ("hostile forged-kernel", b"crashed: fault 13"),
                  ("hostile storm", b"hostile: storm survived"), ("hostile names", b"hostile: names stopped in time"), ("hello", b"hello from a Linux program!"),
                  ("procs", b"procs: 29/29 passed"), ("procs after9", b"stopped by signal 9\r\n\x1b[0m\x1b[91m"), ("procs strangers", b"procs: strangers refused"), ("trap memory", b"arena_out_of_memory"), ("mem", b"heap: "), ("trap memory", b"clotted, and restarted"), ("hello", b"hello from a Linux program!"), ("ptys careless", b""), ("users", b"users: 38/38 passed"), ("ptys bigwrite", b"bigwrite: wrote 100000 of 100000"), ("ptys bigwritev", b"bigwritev: wrote 100000 of 100000"), ("serve self", b"serve: 20/20 passed"), ("serve nocard", b"connect unreachable, datagram harmless"), ("ptys timing", b"timing: 4 of 4 right"), ("procs junk", b"procs: junk 6/6 refused"), ("procs2", b"procs2: 22 of 22 right"), ("ptys", b"ptys: 32/32 passed"), ("ptys console", b"console: 4 of 4 right", b"tmu", b"type:flush", b"type:now", b"type:drain"), ("procs2 edges", b"procs2: edges 12 of 12 right"),
                  ("procs", b"procs: 29/29 passed"), ("hello", b"hello from a Linux program!"),
                  ("files make", b"files: made"), ("files check", b"files: persisted and removed"), ("df", b"disk: 0 KiB used of"),
                  ("write n.txt shared", b""), ("files read /root/n.txt", b"holds [shared]"),
                  ("trap", b"clotted, and restarted"), ("df", b"disk: 0 KiB used of"), ("files make", b"files: made"), ("files check", b"files: persisted and removed"),
                  ("rawkeys", b"rawkeys: %d bytes: ^[[200~%s#state^[[201~^[[A" % (len(PASTE) + 21, PASTE), b"\x1b[200~" + PASTE + b"#state\x1b[201~\x1b[A\r", b"rawkeys: ready"),
                  ("rawkeys", b"stopped: Ctrl-C three times", b"\x03\x03\x03", b"rawkeys: ready"),
                  ("echo " + "y" * 4100, b"Nothing was run"), ("flood", b"yyyy", 1.5), ("sleep-forever", b"not a command"), ("selftest", b"SELFTEST PASS"), ("mem", b"heap: ")])
    # Network: a web server on this machine, reached from BloodOS through QEMU's user network as 10.0.2.2.
    import http.server, threading, functools
    os.makedirs("build/www", exist_ok=True); big = os.urandom(3000000); want = 0
    open("build/www/small.txt", "w").write("hello from the host\n"); open("build/www/big.bin", "wb").write(big)
    for b in big: want = (want * 31 + b) & 0xFFFFFFFFFFFFFFFF
    class Quiet(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *a): pass
    web = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory="build/www")); port = web.server_address[1]
    threading.Thread(target=web.serve_forever, daemon=True).start()
    steps = [("net", b"net: virtio card, address 10.0.2.15"), (f"fetch 10.0.2.2 {port} /small.txt", b"200 OK, body 20 bytes"),
             (f"fetch 10.0.2.2 {port} /big.bin", f"body 3000000 bytes, sum {want:x}".encode()), ("fetch 10.0.2.2 9 /", b"connect failed, errno 111"),
             ("fetch localhost 80", b"localhost is 127.0.0.1"), ("hostile", b"hostile: 40/40 refused"), (f"fetch 10.0.2.2 {port} /small.txt", b"200 OK, body 20 bytes")]
    # Name lookups need something answering DNS on port 53 of this machine, which only root may open.
    dns = None
    try:
        import socket as so, struct
        dns = so.socket(so.AF_INET, so.SOCK_DGRAM); dns.bind(("127.0.0.1", 53))
        def answer():
            while True:
                q, who = dns.recvfrom(2048); i = 12
                while i < len(q) and q[i]: i += q[i] + 1
                kind = q[i + 1:i + 3]; ask = q[12:i + 5]
                if kind == b"\x00\x01": dns.sendto(q[:2] + b"\x81\x80\x00\x01\x00\x01\x00\x00\x00\x00" + ask + b"\xc0\x0c\x00\x01\x00\x01\x00\x00\x00\x3c\x00\x04" + so.inet_aton("10.0.2.2"), who)
                else: dns.sendto(q[:2] + b"\x81\x80\x00\x01\x00\x00\x00\x00\x00\x00" + ask, who)
        threading.Thread(target=answer, daemon=True).start()
        open("build/t/resolv.conf", "w").write("nameserver 10.0.2.2\n"); specs.append("/etc/resolv.conf=build/t/resolv.conf")
        steps.append((f"fetch made.up.name.test {port} /small.txt", b"made.up.name.test is 10.0.2.2"))
    except OSError:
        dns = None
    # Incoming connections: QEMU forwards two ports of this machine (127.0.0.1 only) to ports 7000 and 7001 inside.
    import socket as so2
    def free_port():
        s = so2.socket(); s.bind(("127.0.0.1", 0)); p = s.getsockname()[1]; s.close(); return p
    def ask(port, text):
        try:
            s = so2.create_connection(("127.0.0.1", port), timeout=10); s.sendall(text); got = b""
            while not got.endswith(b"\n"):
                r = s.recv(100)
                if not r: break
                got += r
            s.close(); return got
        except OSError: return b""
    in1, in2 = free_port(), free_port()
    def outside(c):      # three callers one after another, then the word that ends it
        good = all(ask(in1, b"hello %d\n" % i) == b"HELLO %d\n" % i for i in range(3))
        return good and ask(in1, b"quit\n") == b"bye\n"
    def inside_only(c):  # bound to 127.0.0.1 inside BloodOS: from outside nothing answers; then Ctrl-C
        got = ask(in2, b"hello\n"); c.sendall(b"\x03"); return got == b""
    def datagrams(c):    # the inside-only port first, so it has had its chance when the open one hears
        u = so2.socket(so2.AF_INET, so2.SOCK_DGRAM)
        for p in (in3, in4): u.sendto(b"hello", ("127.0.0.1", p)); time.sleep(.3)
        u.close(); return True
    in3, in4 = free_port(), free_port()
    steps += [("serve udp 7002", b"heard it, the inside one nothing", datagrams, b"udp: waiting"), ("serve self", b"serve: 20/20 passed"), ("serve 7000", b"told to quit", outside, b"listening on 7000"),
              ("serve 7001 127.0.0.1", b"^C", inside_only, b"listening on 7001"), ("net", b"net: virtio card")]
    subprocess.run(["./mkimage.py", "build/test-net.img", *specs], check=True, stdout=subprocess.DEVNULL)
    good &= boot("NET", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-net.img", "-nic",
                         f"user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:{in1}-:7000,hostfwd=tcp:127.0.0.1:{in2}-:7001,hostfwd=udp:127.0.0.1:{in3}-:7002,hostfwd=udp:127.0.0.1:{in4}-:7003"], "512", steps)
    if dns is None: print("   skipped: name lookup (needs root, to answer DNS on port 53)")
    # The keep drive: files survive restarts, traps and power cuts (QEMU killed outright), and a damaged,
    # foreign, shrunken or full drive is refused or worked around, never a reason to trap.
    import random
    print("KEEP"); kimg = "build/t/keep.img"; kept_ok = True
    def keep_run(cmds, cut=None, img=kimg, secs=120):
        d = tempfile.mkdtemp(); s = d + "/ser"
        p = subprocess.Popen(["qemu-system-x86_64", *ACCEL, "-m", "512", "-display", "none", "-no-reboot", "-serial", f"unix:{s},server=on,wait=off",
                              "-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img",
                              "-drive", f"file={img},if=none,format=raw,id=keep", "-device", "virtio-blk-pci,drive=keep"], stderr=subprocess.DEVNULL)
        for _ in range(100):
            try: c = socket.socket(socket.AF_UNIX); c.connect(s); break
            except OSError: time.sleep(.1)
        c.settimeout(.2); log = b""
        def until(want, t):
            nonlocal log; end = time.time() + t; n = len(log)
            while time.time() < end:
                try: log += c.recv(65536)
                except socket.timeout: pass
                if want in log[n:]: return True
            return False
        alive = until(PROMPT, secs)
        for line in cmds:
            if not alive: break
            for ch in line.encode() + b"\r": c.sendall(bytes([ch])); time.sleep(.003)
            alive = until(PROMPT, secs)
        if alive and cut:   # start writing for ever, and pull the plug at some moment after a known save
            for ch in b"keeps loop %d\r" % cut[0]: c.sendall(bytes([ch])); time.sleep(.003)
            alive = until(b"keeps: synced %d" % (cut[0] + 1), secs); time.sleep(cut[1]); until(b"\x00never", .05)
        p.kill(); p.wait()
        return log if alive else log + b"\nDID NOT ANSWER"
    def step(name, good):
        global kept_ok
        print("  ", "ok  " if good else "FAIL", name); kept_ok = kept_ok and good
        if not good: print("     last output:", out[-700:].decode("latin1"))
    def blank(mb):
        if os.path.exists(kimg): os.remove(kimg)
        with open(kimg, "wb") as f: f.truncate(mb << 20)
    def version(log):
        m = re.findall(rb"keeps: whole, 12 files, version (\d+)", log); return int(m[-1]) if m else -1
    blank(64)
    out = keep_run(["keep", "keeps write 1", "keeps check", "write note.txt kept words", "sync"])
    step("sync at the prompt says it is saved, with another sync on the disk", b"sync: saved" in out)
    step("a blank drive is taken into use", b"nothing saved yet" in out and b"keeps: wrote 1" in out and version(out) == 1)
    out = keep_run(["keeps check", "cat note.txt", "trap", "keeps check", "cat note.txt", "keep"])
    step("files are there after a restart, with their modes", out.count(b"keeps: whole, 12 files, version 1") == 2 and b"DAMAGED" not in out)
    step("files are there after a kernel trap", out.count(b"kept words") >= 2 and b"clotted, and restarted" in out)
    cuts = 0; at = 1
    for i in range(int(os.environ.get("CUTS", "6"))):
        out = keep_run([], cut=(at, random.random() * 1.5))
        synced = [int(x) for x in re.findall(rb"keeps: synced (\d+)", out)]
        back = keep_run(["keeps check"]); v = version(back)
        if synced and v >= max(synced) and b"DAMAGED" not in back and b"DID NOT ANSWER" not in back: cuts += 1; at = v
        else: print("     cut", i, "synced", synced[-3:], "found", v, back[-300:]); break
    step("power cut while writing, %d times: boots, files whole, nothing synced is lost" % cuts, cuts == int(os.environ.get("CUTS", "6")))
    # Damage: flip bytes all through the newest copy; the one before it must be used.
    size = os.path.getsize(kimg); before = version(keep_run(["keeps write 50", "keeps write 51", "keeps check"]))
    head = open(kimg, "rb").read(4096 + size // 2 + 4096); slot = int.from_bytes(head[16:24], "little") * 512
    seqs = [int.from_bytes(head[4096 + w * slot + 8:4096 + w * slot + 16], "little") for w in (0, 1)]; newest = seqs.index(max(seqs))
    with open(kimg, "r+b") as f:
        for _ in range(200): f.seek(4096 + newest * slot + 4096 + random.randrange(0, 400000)); f.write(os.urandom(3))
    out = keep_run(["keep", "keeps check"])
    step("a damaged save is passed over for the one before", b"the one before it" in out and 0 < version(out) <= before and b"DAMAGED" not in out and b"trap:" not in out)
    with open(kimg, "r+b") as f: f.seek(4096 + (1 - newest) * slot + 4096 + 100); f.write(os.urandom(64))
    out = keep_run(["keep", "keeps check", "write x.txt y", "keep"])
    step("both saves damaged: said so, nothing written, no trap", out.count(b"NOT SAVING: both saves") >= 2 and b"keeps: no files" in out and b"trap:" not in out)
    out = keep_run(["keep format", "keeps write 5", "keep"]); out2 = keep_run(["keeps check"])
    step("keep format wipes it and it works again", b"keep: wiped" in out and version(out2) == 5)
    with open(kimg, "r+b") as f: f.truncate(size // 2)
    out = keep_run(["keep", "keeps check", "write x.txt y"])
    step("a drive that shrank is refused", b"smaller than when it was set up" in out and b"trap:" not in out and b"DID NOT" not in out)
    with open(kimg, "wb") as f: f.write(os.urandom(8 << 20))
    out = keep_run(["keep", "write x.txt y", "keep"])
    step("a drive full of noise is refused, and not written to", out.count(b"not a BloodOS keep drive") >= 2 and b"trap:" not in out and open(kimg, "rb").read(512) != bytes(512))
    blank(3)
    out = keep_run(["keeps fill 3", "keep", "keeps write 2", "keeps check"]); out2 = keep_run(["keeps check"])
    step("a full drive says ENOSPC at fsync, and takes files again once they fit", b"fsync says -1 (errno 28)" in out and b"trap:" not in out and version(out2) == 2)
    with open(kimg, "wb") as f: f.truncate(20000)
    out = keep_run(["keep", "write x.txt y"])
    step("a tiny drive is refused", b"too small" in out and b"trap:" not in out and b"DID NOT" not in out)
    os.remove(kimg); good &= kept_ok
else:
    print("LINUX\n   skipped: no C compiler")
# remote/blood-vm itself, on a terminal of its own: a long paste must come in once, whole and in order. (Typing that
# goes through QEMU's mux to a virtio port does not: the mux repeats its 32-byte buffer.)
print("BLOOD-VM"); import pty, select
pid, fd = pty.fork()
if pid == 0:
    os.environ.update(BLOODOS_DIR=os.getcwd(), BLOODOS_KEEP="none", BLOODOS_NET="none", TERM="xterm", BLOODOS_ACCEL=os.environ.get("ACCEL", "tcg"))
    os.execvp("bash", ["bash", "remote/blood-vm"])
def tread(want, secs):
    out = b""; end = time.time() + secs
    while time.time() < end and not want(out):
        if select.select([fd], [], [], .1)[0]:
            try: out += os.read(fd, 65536)
            except OSError: break
    return out
up = PROMPT in tread(lambda o: PROMPT in o, 120); tread(lambda o: False, 1)
body = b"".join(b"%04d." % i for i in range(700)); os.write(fd, b"echo " + body + b"\r")
out = tread(lambda o: PROMPT in o, 60); pasted = up and out.count(body) == 2
print("  ", "ok  " if pasted else "FAIL", "3,500 characters pasted into a real terminal"); good &= pasted
if not pasted: print(repr(out[-600:]))
os.write(fd, b"\x01x"); off = b"BloodOS is off" in tread(lambda o: b"BloodOS is off" in o, 20)
print("  ", "ok  " if off else "FAIL", "Ctrl-A x turns it off"); good &= off
os.close(fd)
# The virtio console: the same socket carries the serial port and the console (as remote/blood-vm sets it up);
# output must arrive whole, and typing and Ctrl-C must work.
# wait=on: QEMU starts once we are connected. If the kernel prints to the port before that, QEMU holds the port back for good.
if os.path.exists("build/test-disk.img"):
    print("VCON"); d = tempfile.mkdtemp(); s = d + "/s"
    p = subprocess.Popen(["qemu-system-x86_64", *ACCEL, "-m", "512", "-display", "none", "-no-reboot", "-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img",
                          "-chardev", f"socket,id=tty,path={s},server=on,wait=on,mux=on", "-serial", "chardev:tty", "-device", "virtio-serial-pci", "-device", "virtserialport,chardev=tty,name=bloodos.console"], stderr=subprocess.DEVNULL)
    for _ in range(100):
        try: c = socket.socket(socket.AF_UNIX); c.connect(s); break
        except OSError: time.sleep(.1)
    c.settimeout(.2); log = b""
    seen = 0    # how far the log has been looked at: what one wait found may have brought the next thing along with it
    def vwait(want, secs):
        global log, seen; end = time.time() + secs
        while True:
            at = log.find(want, seen)
            if at >= 0: seen = at + len(want); return True
            if time.time() >= end: return False
            try: log += c.recv(1 << 20)
            except socket.timeout: pass
    def vtype(line):
        for ch in line: c.sendall(bytes([ch])); time.sleep(.005)
    vok = vwait(PROMPT, 120)
    for name, line, want in (("hello", b"hello\r", b"hello from a Linux program"), ("a write of 100,000 bytes", b"ptys bigwrite\r", b"wrote 100000 of 100000")):
        if vok: vtype(line); vok = vwait(want, 120) and vwait(PROMPT, 30)
        print("  ", "ok  " if vok else "FAIL", name)
    if vok:
        n0 = len(log); vtype(b"ptys bigwrite\r"); vwait(b"wrote 100000", 120); whole = log[n0:].count(b".") == 100000 - 100000 // 64
        print("  ", "ok  " if whole else "FAIL", "every byte of it arrived"); vok = vok and whole
    if vok:
        # A slow reader: it stops for 4 seconds, then takes 4 KB every 5 ms. Three long writes must arrive whole.
        n0 = len(log); vtype(b"ptys bigwrite\r"); time.sleep(.5); vtype(b"ptys bigwrite\r"); time.sleep(.5); vtype(b"ptys bigwrite\r"); time.sleep(4)
        c.settimeout(.005); end = time.time() + 120
        while time.time() < end and log[n0:].count(b"wrote 100000") < 3:
            try: log += c.recv(4096)
            except socket.timeout: pass
            time.sleep(.005)
        c.settimeout(.2); vwait(PROMPT, 5); whole = log[n0:].count(b".") == 3 * (100000 - 100000 // 64)
        print("  ", "ok  " if whole else "FAIL", "a reader that stops and then reads slowly loses nothing"); vok = vok and whole
    if vok: vtype(b"flood\r"); vwait(b"yyyy", 60); time.sleep(1); c.sendall(b"\x03"); vok = vwait(PROMPT, 15); print("  ", "ok  " if vok else "FAIL", "Ctrl-C stops a flood")
    p.kill(); p.wait(); good &= vok
def on_disk(img):
    # The names of every file on a disk image, read from its own table however long that is.
    with open(img, "rb") as f:
        n = struct.unpack("<8sQ48x", f.read(64))[1]; table = [struct.unpack("<8Q", f.read(64)) for _ in range(n)]; names = set()
        for e in table: f.seek(e[0]); names.add(f.read(e[1]))
    return names
head = on_disk("disk.img") if os.path.exists("disk.img") else set()
if b"/bin/claude" in head:
    # Real OpenSSH from this machine, when the disk has sshd and this machine has ssh: a key made for this run only
    # (in build/, never in the repository), a port forwarded on 127.0.0.1, and a second key that must be refused.
    import socket as so3
    ssh_steps, ssh_args = [], []
    if b"/usr/sbin/sshd" in head and shutil.which("ssh") and shutil.which("ssh-keygen"):
        os.makedirs("build/t/ssh", exist_ok=True)
        for k in ("ok", "other"):
            for f in (f"build/t/ssh/{k}", f"build/t/ssh/{k}.pub"):
                if os.path.exists(f): os.remove(f)
            subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", f"build/t/ssh/{k}"], check=True)
        s = so3.socket(); s.bind(("127.0.0.1", 0)); sshp = s.getsockname()[1]; s.close()
        ssh_args = ["-nic", f"user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:{sshp}-:22", "-append", "sshkey=" + " ".join(open("build/t/ssh/ok.pub").read().split()[:2])]
        def ssh(c, key, cmd, feed=None):
            a = ["ssh", "-p", str(sshp), "-i", f"build/t/ssh/{key}", "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null", "-o", "IdentitiesOnly=yes",
                 "-o", "BatchMode=yes", "-o", "ConnectTimeout=90", "-o", "LogLevel=ERROR", "root@127.0.0.1", cmd]
            out = {}
            def run():
                try: r = subprocess.run(a, capture_output=True, timeout=150, input=feed); out["r"] = (r.returncode, r.stdout)
                except subprocess.TimeoutExpired: out["r"] = (-1, b"")
            th = threading.Thread(target=run); th.start()
            while th.is_alive():    # keep reading the serial line meanwhile
                try: c.recv(65536)
                except OSError: pass
            return out["r"]
        def over_ssh(c):
            time.sleep(2)
            a = ssh(c, "ok", "echo over-ssh; id -u; exit 7"); b = ssh(c, "other", "echo no"); d = ssh(c, "ok", "wc -c", b"x" * 100000)
            good = a == (7, b"over-ssh\n0\n") and b[0] == 255 and b[1] == b"" and d == (0, b"100000\n")
            if not good: print("     ssh said:", a, b, d)
            c.sendall(b"ps\r"); return good
        ssh_steps = [("ps", b"/usr/sbin/sshd"), ("start-sshd", b"/usr/sbin/sshd", over_ssh, b"already running"), ("kill all", b""), ("hello", b"hello from a Linux program"), ("ps", b"nothing is running")]
    # The everyday tools, when the disk has them: Python, and git cloning over http from a repository made for this
    # run and served from this machine (only on 127.0.0.1, only while the suite runs).
    daily = []
    if not ssh_steps: print("   skipped: ssh into it (no sshd on the disk, or no ssh here)")
    if b"/bin/python3" in head: daily += [("python3 -c 'import json, hashlib, subprocess; print(json.dumps([hashlib.sha256(b\"x\").hexdigest()[:8], subprocess.run([\"echo\", \"sub\"], capture_output=True).stdout.decode().strip()]))'", b'["2d711642", "sub"]')]
    if b"/bin/python3" in head:
        # Folders keep a list of what is in them: many files, a folder moved with all inside it, names freed and used again.
        daily += [("python3 -c 'import os, shutil; r = \"/root/many\"; [os.makedirs(f\"{r}/a/d{i}\") for i in range(30)]; [open(f\"{r}/a/d{i % 30}/f{i}\", \"w\").close() for i in range(3000)]; [os.remove(f\"{r}/a/d{i % 30}/f{i}\") for i in range(0, 3000, 3)]; [open(f\"{r}/a/d{i % 30}/g{i}\", \"w\").close() for i in range(500)]; os.rename(r + \"/a\", r + \"/b\"); n = sum(len(f) for _, _, f in os.walk(r)); one = len(os.listdir(r + \"/b/d7\")); ok = os.path.exists(r + \"/b/d7/g7\") and not os.path.exists(r + \"/a\"); shutil.rmtree(r); print(\"many:\", n, one, ok, os.path.exists(r))'", b"many: 2500 117 True False")]
    if any(n.endswith(b"/ensurepip/__init__.py") for n in head): daily += [("bash -c 'python3 -m venv /tmp/v && /tmp/v/bin/pip --version'", b"from /tmp/v/lib/python3")]
    # A package made, packed and installed by npm without any network, then used by node.
    if b"/bin/npm" in head: daily += [("bash -c 'mkdir -p /tmp/pk/left /tmp/pk/app && cd /tmp/pk/left && echo \"{\\\"name\\\":\\\"left\\\",\\\"version\\\":\\\"1.0.0\\\",\\\"main\\\":\\\"i.js\\\"}\" > package.json && echo \"module.exports = s => s + s.length\" > i.js && npm pack --silent >/dev/null && cd ../app && npm init -y >/dev/null && npm install --offline --no-audit --no-fund ../left/left-1.0.0.tgz >/dev/null 2>&1; node -e \"console.log(require(\\\"left\\\")(\\\"npm-\\\") + \\\"/\\\" + require(\\\"os\\\").cpus().length)\"'", b"npm-4/1\r\n")]
    # Every folder lists itself and the one above it first.
    daily += [("bash -c 'mkdir /tmp/dots && cd /tmp/dots && touch x && echo $(ls -a | tr \"\\n\" \" \")'", b". .. x\r\n")]
    if b"/usr/lib/git-core/git-remote-http" in head and shutil.which("git"):
        import http.server, functools
        shutil.rmtree("build/t/daily", ignore_errors=True); os.makedirs("build/t/daily/www")
        for cmd in (["git", "init", "-q", "build/t/daily/work"], ["git", "-C", "build/t/daily/work", "-c", "user.name=t", "-c", "user.email=t@example.com", "commit", "-q", "--allow-empty", "-m", "served-over-http"],
                    ["git", "clone", "-q", "--bare", "build/t/daily/work", "build/t/daily/www/repo.git"], ["git", "-C", "build/t/daily/www/repo.git", "update-server-info"]):
            subprocess.run(cmd, check=True, capture_output=True)
        class Quiet(http.server.SimpleHTTPRequestHandler):
            def log_message(self, *a): pass
        web = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory="build/t/daily/www")); threading.Thread(target=web.serve_forever, daemon=True).start()
        daily += [("bash -c 'cd /tmp && git clone -q http://10.0.2.2:%d/repo.git cloned && git -C cloned log --oneline | cat'" % web.server_address[1], b" served-over-http\r\n")]
        if not ssh_args: ssh_args = ["-nic", "user,model=virtio-net-pci"]
    good &= boot("CLAUDE", ["-kernel", "build/bloodos.bin", "-initrd", "disk.img", *ssh_args], "2G", ssh_steps + daily +
                 [("bash -c 'for w in a b c; do echo $w; done | wc -l'", b"3\r\n"),
                  ("bash -c 'echo %s | wc -c'" % ("x" * 150), b"151\r\n"), ("A=1 B=2 bash -c 'echo $A$B'", b"12\r\n"),
                  ("write s.sh #!/bin/echo scripted", b""), ("/root/s.sh", b"scripted /root/s.sh"), ("rm s.sh", b""), ("bash -c 'cd /tmp; git init -q r; cd r; echo hi >a; git add a'", b""),
                  ("bash -c 'echo \"#!/usr/bin/env bash\" > /tmp/e; echo \"echo env-\\$((40+2))\" >> /tmp/e; chmod +x /tmp/e; /tmp/e'", b"env-42"), ("bash -c 'ln -s four /tmp/ln; stat -c size=%s /tmp/ln'", b"size=4"), ("bash -c 'cd /tmp/r; git config user.name t'", b""), ("bash -c 'cd /tmp/r; git config user.email t@example.com'", b""),
                  ("bash -c 'cd /tmp/r; git commit -qm one; git log --oneline | cat'", b" one\r\n"),
                  ("bash -c 'tmux new -d \"echo ran > /root/t.txt\"; sleep 3; cat /root/t.txt'", b"ran\r\n"),
                  ("tmux", b"in23side", b"echo in$((20+3))side; exit\r", b"0:bash"),
                  # Detach (Ctrl-B d): the prompt comes back, tmux stays; another program runs beside it; attach finds it.
                  ("tmux", b"detached", b"MARK=kept-$((3+4))\r\xff\xff\x02\xffd", b"0:bash"), ("ps", b"/bin/tmux"), ("tmux ls", b"1 windows"),
                  ("bash -c 'seq 3 | wc -l'", b"3\r\n"),
                  ("bash -c 'echo up; sleep 100'", b"up\r\n", 1), ("ps", b"/bin/tmux"),    # Ctrl-C is for the program in front only
                  ("tmux attach", b"kept-7", b"echo $MARK; exit\r", b"0:bash"), ("ps", b"nothing is running"),
                  # Nobody reads the serial line for 8 seconds while a program floods it: a clock in the background must not lose time.
                  ("bash -c 'tmux new -d \"while sleep 1; do date +%s >> /root/clock; done\"'", b""),
                  ("flood", b"yyyy", 8.0),
                  ("bash -c 'tmux kill-server; awk \"NR>1 && \\$1-p>3 {bad++} {p=\\$1} END {print (NR>3 ? \\\"gaps\\\" : \\\"short\\\"), bad+0}\" /root/clock'", b"gaps 0"),
                  # Keys typed while a program runs, and not read by it, go to the prompt afterwards.
                  ("bash -c 'sleep 3'", b"hello from a Linux program", b"hello\r", b"sleep 3"),
                  # A terminal's own answers are not typing, and Ctrl-C throws away what was typed before it.
                  ("bash -c 'sleep 3; :'", b"\nclean\r", b"\x1b[I\x1b[24;80Recho cl\x1b[O\x1b]11;rgb:0/0/0\x07ean\r", b"sleep 3"),
                  ("bash -c 'sleep 4; :'", b"\nright\r", b"echo wrong \x03echo right\r", b"sleep 4"),
                  ("claude --version", b"(Claude Code)"), ("claude --help", b"Usage: claude"), ("claude auth status", b'"loggedIn": false')], shots)
print("ALL PASS" if good else "FAILED"); sys.exit(not good)
