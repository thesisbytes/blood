#!/usr/bin/env python3
"""Boots BloodOS in QEMU three ways (BIOS, UEFI, with a disk of Linux programs), types at the shell, checks the answers."""
import shutil, struct, re, subprocess, sys, time, os, socket, tempfile, threading
PROMPT = b"blood> \x1b[0m"
# A sign-in code the length of a real one, pasted with the markers a terminal wraps a paste in.
PASTE = b"abcDEF0123456789-_" * 12
# ACCEL=kvm ./test.py runs everything with hardware acceleration instead of plain emulation.
ACCEL = ["-accel", "kvm", "-cpu", "host"] if os.environ.get("ACCEL") == "kvm" else ["-cpu", "max"]
# PIECES=8k: files in pieces of 8 KB, not 2 MB. KEEPCHECK=1: every save reads back what it did not write and compares it
# with memory; if they differ the kernel says "keepcheck:" and saves no more, which fails whatever test it happens in.
PIECES = " ".join(w for w, on in (("pieces=8k", os.environ.get("PIECES") == "8k"), ("keepcheck", os.environ.get("KEEPCHECK") == "1")) if on)
# How long one step may take. Plain emulation on a warm laptop needs minutes where KVM needs seconds.
LONG = int(os.environ.get("LONG", "120" if os.environ.get("ACCEL") == "kvm" else "400"))    # LONG=1500 ./test.py on a busy machine

def boot(name, args, mem, steps, shots=None, keyboard=False):
    if os.environ.get("ONLY", name) != name: return True    # ONLY=LINUX ./test.py runs one part (KEEP always runs)
    print(name)
    # PIECES=8k ./test.py: every machine started with a kernel and a command line keeps files in pieces of 8 KB, not
    # 2 MB, so that the small files of all these tests have borders in them (docs/pieces.md).
    if PIECES and "-kernel" in args:
        args = list(args)
        if "-append" in args: args[args.index("-append") + 1] += " " + PIECES
        else: args += ["-append", PIECES]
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
        ok = wait(want, LONG) and wait(PROMPT, LONG)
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
PROGS = ("hello", "threads", "hostile", "files", "flood", "events", "fetch", "rawkeys", "signals", "procs", "procs2", "keeps", "ptys", "serve", "users", "model", "maps", "locks", "svc", "cow", "cowx", "links", "churn", "lockrand", "lkeep", "pieces", "kp", "kr", "who", "grp", "owners")
for prog in PROGS:
    for flags in (["-static"], []):
        if subprocess.run(["cc", "-O2", *flags, f"programs/{prog}.c", "-o", f"build/t/{prog}", "-lpthread", "-lm"], capture_output=True).returncode == 0:
            specs.append(f"/bin/{prog}=build/t/{prog}"); break
# With a compiler here every program must build: a part left out quietly looks like a part that passed.
if shutil.which("cc") and len(specs) != len(PROGS): print("FAIL: a test program does not compile"); good = False
if len(specs) == len(PROGS):
    subprocess.run(["./mkimage.py", "build/test-disk.img", *specs, "/bin/sync=@hello"], check=True, stdout=subprocess.DEVNULL)
    good &= boot("LINUX", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img"], "512",
                 [("hello", b"hello from a Linux program! kernel=Linux"), ("size", b"size: "), ("sync", b"sync: there is no keep drive"), ("missing", b"system call"), ("threads", b"counter=1200000 (want 1200000) joined=15"), ("events", b"events: all good"),
                  ("hostile", b"hostile: 40/40 refused"), ("hostile jump", b"crashed: fault 14"), ("hostile reserve", b"hostile: a user filled the disk as far as it may, and root still has room"), ("df", b"disk: 0 KiB used of"),
                  ("links", b"links: 17/17 passed"), ("links through", b"links: through 47 of 47 right"), ("links shut", b"links: shut: 0 of 480 answers"), ("pieces rand 1 3000", b"pieces: rand 1 3000 a857c263e8aef7e0"), ("pieces rand 2 3000", b"pieces: rand 2 3000 d2b5ddee3d1f4b53"), ("pieces grow 7", b"pieces: grew 7 MB whole"), ("hostile behind", b"hostile: a big file with another behind it grew on to nine tenths of the room"), ("hostile holes", b"hostile: a big file went into memory full of small holes"), ("links pair", b"links: pair 0"), ("rm /tmp/pair1", b"rm /tmp/pair1"), ("links single", b"links: single right"), ("links rand 1 3000", b"links: rand 1 3000 1a601d2ead52587a"), ("links rand 2 3000", b"links: rand 2 3000 9b31c868bd93a459"), ("links edges", b"links: edges 6 of 6 right"), ("links sym 1 20000", b"links: sym 1 20000 e61c8569b81767c7"), ("churn rand 1 20000", b"RAND 1 20000 1b1ec6da205b72ff"), ("churn half 20000 2", b"listed 20000"),
                  ("hostile bigfile", b"hostile: one file took nearly all of the room"), ("hostile churn", b"hostile: six fillings of a folder, the slowest like the fastest"), ("hostile spare", b"hostile: a big file leaves the rest to others"), ("df", b"disk: 0 KiB used of"),
                  ("cow", b"cow: 10/10 passed"), ("cow many", b"cow: 200 forks of 64 MB right"), ("cow after", b"cow: 40 times fork, then write 64 MB: right"),
                  ("cowx tree 1 1", b"TREE bad 0"), ("cowx threads", b"THREADS bad 0 alarms yes"), ("cowx holders 60", b"HOLDERS 60 bad 0"), ("cowx chain 50", b"CHAIN 50 bad 0"),
                  ("signals", b"signals: all good"), ("hostile badhandler", b"crashed: fault 13"), ("hostile badstack", b"stack is not writable"),
                  ("hostile forged", b"forged frame survived with clean flags"), ("hostile forged-kernel", b"crashed: fault 13"),
                  ("hostile storm", b"hostile: storm survived"), ("hostile names", b"hostile: names stopped in time"), ("hello", b"hello from a Linux program!"),
                  ("maps", b"maps: 38 of 38 right"), ("lockrand 1 20000", b"20000 165408a35e9aa938"), ("lockrand kill", b"kill: good"), ("lockrand alarm", b"alarm: good"), ("lockrand many", b"errno 37"), ("locks", b"locks: 31/31 passed"), ("procs", b"procs: 30/30 passed"), ("procs after9", b"stopped by signal 9\r\n\x1b[0m\x1b[91m"), ("procs strangers", b"procs: strangers refused"), ("trap memory", b"arena_out_of_memory"), ("mem", b"heap: "), ("trap memory", b"clotted, and restarted"), ("hello", b"hello from a Linux program!"), ("ptys careless", b""), ("users", b"users: 38/38 passed"), ("ptys bigwrite", b"bigwrite: wrote 100000 of 100000"), ("ptys bigwritev", b"bigwritev: wrote 100000 of 100000"), ("serve self", b"serve: 20/20 passed"), ("serve nocard", b"connect unreachable, datagram harmless"), ("ptys timing", b"timing: 4 of 4 right"), ("procs junk", b"procs: junk 6/6 refused"), ("procs2", b"procs2: 22 of 22 right"), ("ptys", b"ptys: 32/32 passed"), ("ptys console", b"console: 4 of 4 right", b"tmu", b"type:flush", b"type:now", b"type:drain"), ("procs2 edges", b"procs2: edges 12 of 12 right"),
                  ("procs", b"procs: 30/30 passed"), ("hello", b"hello from a Linux program!"),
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
    # A small machine, where running out bites: a user fills it with files and gives them long names; root can still make one.
    good &= boot("SMALL", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img"], "300", [("cowx deep 40000", b"DEEP root may still make one: yes"), ("hello", b"hello from a Linux program!"),
                                                                                                  ("bash-less", b"") if False else ("df", b"disk: ")])
    # Users that exist (docs/users.md): real files, and a reader always finds root, sshd and nobody as they must be.
    good &= boot("USERS", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img"], "512",
                 [("who sound", b"who: root, sshd and nobody are as they must be, and root is the only user 0 (3 users)"), ("adduser ann", b"adduser: ann is user 1000, with the folder /home/ann"),
                  ("adduser other", b"adduser: other is user 1001"), ("adduser ann", b"ann is there already"), ("adduser a:b", b"adduser: a name is"), ("adduser root", b"root is there already"),
                  ("who is ann", b"who: ann is user 1000, group 1000, home /home/ann"), ("who as ann", b"who: ann got nowhere (20 tries), and wrote in its own folder"),
                  ("deluser root", b"is the system's own and stays"), ("deluser other", b"deluser: other is gone"), ("adduser next", b"adduser: next is user 1002"), ("who count", b"who: 5 users"),
                  ("who break second0", b"broken (second0): done"), ("who sound", b"and root is the only user 0 (5 users)"), ("who is toor", b"who: no toor"),
                  ("who break colon", b"broken (colon): done"), ("who sound", b"and root is the only user 0 (7 users)"), ("who is fine", b"who: fine is user 1501"),
                  ("who break noise", b"broken (noise): done"), ("who sound", b"and root is the only user 0 (3 users)"), ("who break noroot", b"broken (noroot): done"), ("who sound", b"and root is the only user 0 (4 users)"),
                  ("who break big", b"broken (big): done"), ("who sound", b"who: root, sshd and nobody are as they must be"), ("adduser late", b"is full (64 KB)"),
                  ("deluser u1", b"is over 64 KB"), ("who break high", b"broken (high): done"), ("who sound", b"and root is the only user 0 (5 users)"), ("who is John.D", b"who: John.D is user 1602"),
                  ("who break link", b"broken (link): done"), ("who sound", b"and root is the only user 0 (3 users)"), ("who break loop", b"broken (loop): done"), ("who sound", b"and root is the only user 0 (3 users)"),
                  ("who break folder", b"broken (folder): done"), ("who sound", b"and root is the only user 0 (3 users)"), ("adduser late", b"nobody was added"), ("who break unfolder", b"broken (unfolder): done"),
                  ("who break gone", b"broken (gone)"), ("who sound", b"and root is the only user 0 (3 users)"), ("who owns 59999", b"user 59999: made"), ("who stays 1003", b"runs something"), ("adduser far", b"adduser: far is user 1004"), ("deluser far", b"far is gone"),
                  ("who owns 1005", b"user 1005: made"), ("adduser far", b"adduser: far is back as user 1004"), ("adduser late", b"adduser: late is user"), ("who is late", b"who: late is user"), ("who as late", b"who: late got nowhere"), ("trap", b"clotted, and restarted"), ("who sound", b"who: root, sshd and nobody are as they must be"), ("hello", b"hello from a Linux program!")])
    # /etc/passwd from the disk image: changed in a copy, never in the image, which a restart after a trap goes back to.
    open("build/t/passwd", "w").write("root:x:0:0:root:/root:/bin/bash\nsshd:x:109:65534::/run/sshd:/bin/false\nnobody:x:65534:65534:nobody:/nonexistent:/bin/false\nann:x:1000:1000::/home/ann:/bin/sh\nbob:x:1001:1001::/home/bob:/bin/sh\n")
    subprocess.run(["./mkimage.py", "build/test-pw.img", "/bin/who=build/t/who", "/etc/passwd=build/t/passwd"], check=True, stdout=subprocess.DEVNULL)
    good &= boot("USERS2", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-pw.img"], "512",
                 [("deluser ann", b"deluser: ann is gone"), ("who is ann", b"who: no ann"), ("trap", b"clotted, and restarted"), ("who is ann", b"who: ann is user 1000"), ("adduser cy", b"cy is user 1002"), ("who count", b"who: 6 users")])
    # Groups that count (docs/users.md): a user is in the groups /etc/group lists it in, a folder with the set-group bit stays
    # shared, and nobody gets into a group by their own doing.
    good &= boot("GROUPS", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img"], "512",
                 [("adduser ann", b"adduser: ann is user 1000"), ("adduser bob", b"adduser: bob is user 1001"), ("adduser eve", b"adduser: eve is user 1002"),
                  ("addgroup house", b"addgroup: house is group 1003"), ("addgroup house", b"house is there already, as group 1003"), ("addgroup a:b", b"addgroup: a name is"),
                  ("adduser ann house", b"adduser: ann is in house now"), ("adduser bob house", b"adduser: bob is in house now"), ("adduser ann house", b"ann is in house already"),
                  ("adduser nobody2 house", b"no such user: nobody2"), ("adduser ann root", b"root's group is the system's own"), ("adduser ann nowhere", b"no such group: nowhere"),
                  ("delgroup ann", b"is the group of user ann and stays"), ("delgroup root", b"root's group is the system's own"), ("adduser ann bob eve", b"usage: adduser NAME, or adduser NAME GROUP"),
                  ("grp share", b"grp: 7 of 7 right"), ("grp in bob house", b"grp: bob is in house"),
                  # A removed group's number is not a new user's while a program is still in it; a long line is shown, and not lost.
                  ("grp held", b"grp: the number of a removed group stays its program's"), ("grp long", b"grp: 900 members are shown and stay"),
                  ("grp in bob house", b"grp: bob is in house"),
                  ("deluser bob house", b"deluser: bob is out of house"), ("grp in bob house", b"grp: bob is not in house"), ("deluser bob house", b"bob is not in house"),
                  # Removed and made again, a user does not find its old groups waiting.
                  ("deluser ann", b"deluser: ann is gone"), ("adduser ann", b"adduser: ann is back as user 1000"), ("grp in ann house", b"grp: ann is not in house"),
                  ("delgroup house", b"delgroup: house is gone"), ("addgroup other", b"addgroup: other is group 1004"),
                  # 3000 random chowns, chmods, mkdirs and opens as six users in changing groups: every answer as on Linux.
                  ("owners 1 3000", b"owners: seed 1 3000 steps 282548fc3fa7295b"), ("owners 2 3000", b"owners: seed 2 3000 steps 62e8e7bf282810c7"),
                  ("trap", b"clotted, and restarted"), ("hello", b"hello from a Linux program!")])
    # Files in pieces (docs/pieces.md), with the pieces made 8 KB so that every file of these tests has borders in it. The
    # numbers of `pieces rand` are Linux's.
    good &= boot("PIECES", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img", "-append", "pieces=8k"], "512",
                 [("pieces rand 1 3000", b"pieces: rand 1 3000 a857c263e8aef7e0"), ("pieces rand 2 3000", b"pieces: rand 2 3000 d2b5ddee3d1f4b53"), ("pieces rand 3 3000", b"pieces: rand 3 3000 44d93816f5bda912"),
                  ("pieces grow 7", b"pieces: grew 7 MB whole"), ("hostile", b"hostile: 40/40 refused"), ("hostile bigfile", b"hostile: one file took nearly all of the room"),
                  ("hostile holes", b"hostile: a big file went into memory full of small holes"), ("hostile behind", b"hostile: a big file with another behind it grew on to nine tenths of the room"),
                  ("links", b"links: 17/17 passed"), ("links rand 1 3000", b"1a601d2ead52587a"), ("maps", b"maps: 38 of 38 right"), ("cow", b"cow: 10/10 passed"), ("locks", b"locks: 31/31 passed"),
                  ("files make", b"files: made"), ("files check", b"files: persisted and removed"), ("trap", b"clotted, and restarted"), ("pieces grow 7", b"pieces: grew 7 MB whole"), ("hello", b"hello from a Linux program!")])
    # Programs that start by themselves (docs/services.md): good ones, one that keeps ending, one that floods its log, one that is
    # not root on a port of its own, and files a hostile hand might leave in /etc/services. None of it may trap, and the prompt answers.
    os.makedirs("build/t/services", exist_ok=True)
    files = {"self": "run /bin/svc stopself\n", "often": "run /bin/svc quit\nevery 2s\n", "slow": "run /bin/svc wait 7\nevery 2s\n", "nightly": "run /bin/svc quit\nat 04:10\n",
             "when": "run /bin/svc quit\nat 25:00\n", "both": "run /bin/svc quit\nat 04:10\nevery 5m\n", "eater": "run /bin/svc eat\nmemory 20M\n", "eats": "run /bin/svc eat\nmemory lots\n", "limits": "run /bin/svc limits\nmemory 20M\n", "late": "run /bin/svc late\nmemory 20M\n", "huge": "run /bin/svc stay\nmemory 68719476736G\n", "stay": "run /bin/svc stay\n", "quit": "run /bin/svc quit\n", "flood": "run /bin/svc flood\n", "big": "run /bin/svc big\n", "deaf": "run /bin/svc deaf\n", "left": "run /bin/svc left\n", "linked": "run /bin/svc stay\n",
             "web": "# not root, one low port\nrun /bin/svc port 80\nuser nobody\nport 80\ndir /tmp\n", "norun": "user root\n", "gone": "run /bin/nothere\n",
             "long": "run /bin/svc stay " + "x" * 100000 + "\n", "who": "run /bin/svc stay\nuser whoever\n", "key": "run /bin/svc stay\nnice 5\n",
             "bytes": "run /bin/svc stay\n\x01\n", "UPPER": "run /bin/svc stay\n"}
    for name, text in files.items(): open("build/t/services/" + name, "w").write(text)
    subprocess.run(["./mkimage.py", "build/test-svc.img", "/bin/svc=build/t/svc", "/bin/hello=build/t/hello", "/var/log/linked.log=@/etc/services/stay",
                    *["/etc/services/%s=build/t/services/%s" % (n, n) for n in files]], check=True, stdout=subprocess.DEVNULL)
    svc = ["-kernel", "build/bloodos.bin", "-initrd", "build/test-svc.img"]
    good &= boot("SERVICES", svc, "512",
                 [("services", b"web: running"), ("svc wait 9", b"svc: waited"), ("services", b"quit: FAILING"), ("hello", b"hello from a Linux program!"),
                  ("cat /var/log/web.log", b"svc: uid 65534, port 80 ok, port 81 refused, /root closed, in /tmp, stdin empty"),
                  ("svc logs flood", b"svc: log short, the one before kept"),
                  ("services", b"linked: REFUSED: its log cannot be written"), ("services", b"norun: REFUSED: it has no run line"), ("services", b"gone: REFUSED: its program is not there"),
                  ("services", b"long: REFUSED: it is empty or longer"), ("services", b"who: REFUSED: user must be"), ("services", b"key: REFUSED: a line it does not know: nice"),
                  ("services", b"bytes: REFUSED: it holds bytes"), ("services", b"UPPER: REFUSED: its name"),
                  ("service stay stop", b"stay: told to end"), ("svc wait 1", b"svc: waited"), ("services", b"stay: stopped by hand"), ("service stay start", b"stay: started"),
                  ("service stay restart", b"told to end"), ("svc wait 2", b"svc: waited"), ("cat /var/log/stay.log", b"svc: asked to end"), ("services", b"stay: running"),
                  ("service nobody stop", b"no such service"),
                  # The same from inside, through /proc/services, as someone signed in would: the list, a stop and a start, and what must be refused.
                  ("svc ask", b"web: running"), ("svc ask flood stop", b"flood: "), ("svc wait 1", b"svc: waited"), ("svc ask", b"flood: stopped by hand"), ("svc ask flood start", b"flood: started, pid"),
                  ("svc ask flood dance", b"usage: service"), ("svc ask2", b"svc: two asked, both answered"), ("svc wait 7", b"svc: waited"), ("services", b"stay: running"),
                  ("svc attack", b"svc: a long line refused, odd bytes refused, a name that is none: no such service, root given up refused, not root refused, not even the list refused"),
                  ("services", b"self: stopped by hand"),
                  # Services that run at times: every two seconds, one whose runs would overlap (left out, and said so in its log), one at a time of day.
                  ("svc count often quitting", b"svc: quitting in often's log: many"), ("svc count slow left", b"svc: left in slow's log: many"), ("svc count slow waited", b"svc: waited in slow's log: "),
                  ("services", b"nightly: not started; its next time is in "), ("services", b"when: REFUSED: at is a time of day"), ("services", b"both: REFUSED: every is a time"),
                  # A service with a memory limit gets that much and no more, and the rest of the machine is not its to take.
                  ("cat /var/log/eater.log", b" MB, then was told no"), ("services", b"eats: REFUSED: memory is a size"), ("services", b"eater: running"),
                  ("cat /var/log/limits.log", b"svc: a helper started, a copy that writes stopped, given back and taken again 10 of 10, shared stopped, a file to read allowed"),
                  ("cat /var/log/late.log", b"it is at its memory limit of 20 MB and gets no more"), ("services", b"huge: REFUSED: memory is a size"),
                  ("svc ask gone start", b"gone was refused"),
                  ("svc logs big", b"svc: log short, the one before kept"), ("cat /var/log/big.log", b"svc: longer refused"),
                  # Stop means stopped, also for one that does not hear it; and what one leaves behind does not keep the next from starting.
                  ("service deaf stop", b"deaf: told to end"), ("services", b"deaf: stopping, 1 still there"), ("svc wait 7", b"svc: waited"), ("services", b"deaf: stopped by hand"), ("service deaf start", b"deaf: started"),
                  ("cat /var/log/left.log", b"left has the port\r\nsvc: left has the port"),
                  # A file written while the machine runs, and one changed: both count from the next start.
                  ("write /etc/services/later run /bin/svc stay", b""), ("service later start", b"later: started"), ("write /etc/services/later run /bin/nothere", b""), ("service later stop", b"told to end"), ("svc wait 1", b"svc: waited"), ("service later start", b"later was refused: its program is not there"), ("service stay dance", b"usage: service"),
                  # After a trap they are all back. After a second trap soon after, none is started, so that somebody can get in.
                  ("trap", b"clotted, and restarted"), ("svc wait 2", b"svc: waited"), ("services", b"stay: running"),
                  ("trap", b"No services were started: the kernel trapped twice"), ("services", b"stay: not started"), ("service stay start", b"stay: started"), ("services", b"stay: running")])
    good &= boot("SERVICES-MEMORY", svc, "512", [("trap memory", b"arena_out_of_memory"), ("svc wait 2", b"svc: waited"), ("services", b"web: running"), ("services", b"stay: running")])
    good &= boot("SERVICES-OFF", svc + ["-append", "noservices"], "512", [("services", b"stay: not started"), ("ps", b"nothing is running"), ("service web start", b"web: started")])
    # A limit on processor time (docs/services.md, `cpu`): one process at 20%, three together at 10%, and a program in front
    # that must get what they may not have. Then stopping: a service at its limit ends as fast as one without.
    cpus = {"hog": "run /bin/svc burn 1\ncpu 20%\n", "herd": "run /bin/svc burn 3\ncpu 10%\n", "lots": "run /bin/svc stay\ncpu lots\n", "none": "run /bin/svc stay\ncpu 0%\n",
            "over": "run /bin/svc stay\ncpu 101%\n", "bare": "run /bin/svc stay\ncpu 20\n", "all": "run /bin/svc stay\ncpu 100%\n"}
    for name, text in cpus.items(): open("build/t/services/cpu-" + name, "w").write(text)
    subprocess.run(["./mkimage.py", "build/test-cpu.img", "/bin/svc=build/t/svc", "/bin/hello=build/t/hello", *["/etc/services/%s=build/t/services/cpu-%s" % (n, n) for n in cpus]], check=True, stdout=subprocess.DEVNULL)
    for name, text in {"self": "run /bin/svc again self\ncpu 20%\n", "left": "run /bin/svc leave\ncpu 20%\n"}.items(): open("build/t/services/dodge-" + name, "w").write(text)
    subprocess.run(["./mkimage.py", "build/test-dodge.img", "/bin/svc=build/t/svc", *["/etc/services/%s=build/t/services/dodge-%s" % (n, n) for n in ("self", "left")]], check=True, stdout=subprocess.DEVNULL)
    share = b"REFUSED: cpu is a share of the processor from 1% to 100%, like 20%"
    good &= boot("SERVICES-CPU", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-cpu.img"], "512",
                 [("services", b"lots: " + share), ("services", b"none: " + share), ("services", b"over: " + share), ("services", b"bare: " + share), ("services", b"all: running"),
                  ("svc share hog 8 14 22", b"svc: hog had between 14% and 22% of the processor"), ("svc share herd 8 6 12", b"svc: herd had between 6% and 12% of the processor"),
                  ("services", b"of its 20%"), ("hello", b"hello from a Linux program!"),
                  # Four programs compute beside it. Without the limits it would get a fifth of the processor and take fifteen seconds.
                  ("svc work 6", b"svc: three seconds of computing took under 6 s"),
                  ("service hog stop", b"told to end"), ("svc wait 3", b"svc: waited"), ("services", b"hog: stopped by hand"),
                  ("cat /var/log/hog.log", b"svc: burner ended after its last work, which took no longer than it should; alarms heard: as they came"),
                  ("service herd stop", b"told to end"), ("svc wait 3", b"svc: waited"), ("services", b"herd: stopped by hand"), ("ps", b"/bin/svc"),
                  ("svc work 4", b"svc: three seconds of computing took under 4 s"),
                  ("service hog start", b"hog: started"), ("svc share hog 5 14 22", b"svc: hog had between 14% and 22% of the processor"), ("trap", b"clotted, and restarted"),
                  ("svc share hog 5 14 22", b"svc: hog had between 14% and 22% of the processor")])
    # Two ways around the limit that there were: asking for one's own restart, and leaving children behind, each worth five free seconds.
    good &= boot("SERVICES-DODGE", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-dodge.img"], "512",
                 [("svc clock", b"svc: a second of writing counts as processor time"), ("svc total self 20 10 24", b"svc: self had between 10% and 24% of the processor in all its runs"),
                  ("svc total left 20 10 24", b"svc: left had between 10% and 24% of the processor in all its runs")])
    # The keep drive: files survive restarts, traps and power cuts (QEMU killed outright), and a damaged,
    # foreign, shrunken or full drive is refused or worked around, never a reason to trap.
    import random
    # The first format, which new drives no longer get: "keepfmt=1" asks the kernel for it.
    print("KEEP"); kimg = "build/t/keep.img"; kept_ok = True; kfmt = "keepfmt=1"
    def keep_run(cmds, cut=None, img=kimg, secs=120, words="", kill=None):
        d = tempfile.mkdtemp(); s = d + "/ser"
        p = subprocess.Popen(["qemu-system-x86_64", *ACCEL, "-m", "512", "-display", "none", "-no-reboot", "-serial", f"unix:{s},server=on,wait=off",
                              "-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img", "-append", (kfmt + " " + words + " " + PIECES).strip() or "none",
                              "-drive", f"file={img},if=none,format=raw,id=keep", "-device", "virtio-blk-pci,drive=keep"], stderr=subprocess.DEVNULL)
        for _ in range(100):
            try: c = socket.socket(socket.AF_UNIX); c.connect(s); break
            except OSError: time.sleep(.1)
        c.settimeout(.2); log = b""
        def until(want, t):
            nonlocal log; end = time.time() + t; n = len(log)
            while time.time() < end:
                try: got = c.recv(65536)
                except socket.timeout: got = None
                except OSError: got = b""
                if got: log += got
                if want in log[n:]: return True
                if got == b"" and p.poll() is not None: return False    # the machine went off
            return False
        alive = until(PROMPT, secs)
        for line in cmds:
            if not alive: break
            for ch in line.encode() + b"\r": c.sendall(bytes([ch])); time.sleep(.003)
            alive = until(PROMPT, secs)
        if alive and cut:   # start writing for ever, and pull the plug at some moment after a known save
            for ch in b"keeps loop %d\r" % cut[0]: c.sendall(bytes([ch])); time.sleep(.003)
            alive = until(b"keeps: synced %d" % (cut[0] + 1), secs); time.sleep(cut[1]); until(b"\x00never", .05)
        if alive and kill:  # the same with any program: start it, wait for a line of its, and pull the plug a moment later
            for ch in kill[0].encode() + b"\r": c.sendall(bytes([ch])); time.sleep(.003)
            alive = until(kill[1], secs); time.sleep(kill[2]); until(b"\x00never", .05)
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
    # ---- The second format (keep2.blood, docs/keep-v2.md): what a blank drive gets ----
    print("KEEP2"); kfmt = ""; kept_ok = True; import struct, shutil as sh2
    every = 1 if os.environ.get("CUTS2") == "all" else int(os.environ.get("CUTS2", "4"))
    def ksum(b, h=0):    # the kernel's checksum (hw_sum in clot.c)
        M = (1 << 64) - 1; n = len(b)
        for (w,) in struct.iter_unpack("<Q", b[:n & ~7]): h = ((h ^ w) * 0x100000001B3) & M; h ^= h >> 29
        for x in b[n & ~7:]: h = ((h ^ x) * 0x100000001B3) & M
        return h ^ (h >> 32) ^ n
    def roots(img):      # both roots of a drive, each with its table if it is one
        f = open(img, "rb").read(); out = []
        for w in (0, 1):
            r = f[(2 + 2 * w) * 512:(3 + 2 * w) * 512]
            if r[:8] != b"BLODROT2" or ksum(r[:504]) != int.from_bytes(r[504:], "little"): out.append(None); continue
            seq, tlen, tsum, count, pieces = struct.unpack("<5Q", r[8:48]); runs = struct.unpack("<%dQ" % pieces, r[64:64 + 8 * pieces])
            table = b"".join(f[4096 + (x >> 32) * 4096:4096 + ((x >> 32) + (x & 0xFFFFFFFF)) * 4096] for x in runs)
            recs = []; at = 0
            while at + 40 <= tlen and len(recs) < count:
                pl, ll, nr = struct.unpack("<HHI", table[at + 32:at + 40]); recs.append((at, pl, ll, nr)); at += 40 + pl + ll + 8 * nr
            out.append(dict(seq=seq, tlen=tlen, count=count, runs=runs, table=bytearray(table), recs=recs, whole=ksum(table) == tsum))
        return out
    def put_root(img, w, r, seq=None, tlen=None, count=None, pieces=None):   # writes a changed table back, with sums that are right
        with open(img, "r+b") as f:
            at = 0
            for x in r["runs"]:
                n = (x & 0xFFFFFFFF) * 4096; f.seek(4096 + (x >> 32) * 4096); f.write(r["table"][at:at + n]); at += n
            head = struct.pack("<8s5Q16x", b"BLODROT2", r["seq"] if seq is None else seq, r["tlen"] if tlen is None else tlen, ksum(bytes(r["table"])),
                               r["count"] if count is None else count, len(r["runs"]) if pieces is None else pieces) + struct.pack("<%dQ" % len(r["runs"]), *r["runs"])
            head = head.ljust(504, b"\0"); f.seek((2 + 2 * w) * 512); f.write(head + struct.pack("<Q", ksum(head)))
    blank(64)
    out = keep_run(["keep", "keeps write 1", "keeps check", "write note.txt kept words", "sync", "keep"])
    step("a blank drive gets the second format", b"format 2" in out and b"sync: saved" in out and version(out) == 1)
    out = keep_run(["keeps check", "cat note.txt", "trap", "keeps check", "cat note.txt", "keep", "keeps write 2", "keeps write 3", "write note.txt three", "keeps write 4", "keep"])
    step("files are there after a restart and after a trap", out.count(b"keeps: whole, 12 files, version 1") == 2 and out.count(b"kept words") >= 2 and b"DAMAGED" not in out)
    rs = roots(kimg)
    step("both roots are whole, one save apart, and a changed file is all a save writes",
         all(rs) and all(r["whole"] for r in rs) and abs(rs[0]["seq"] - rs[1]["seq"]) == 1 and re.search(rb"wrote (4|8|12) KiB", out.split(b"three")[-1]) is not None)
    good_img = kimg + ".good"; sh2.copy(kimg, good_img); new = 0 if rs[0]["seq"] > rs[1]["seq"] else 1; blocks = (os.path.getsize(kimg) // 512 - 8) // 8
    # A power cut at every write of a save, or every few (CUTS2=all for every one): the files are version 4 or 5, whole.
    cuts = 0; n = 1; whole = True
    while whole and n < 400:
        sh2.copy(good_img, kimg); out = keep_run(["keeps write 5"], words="keepcut=%d" % n); done = b"keeps: wrote 5" in out
        if b"DID NOT ANSWER" not in out: break
        back = keep_run(["keeps check", "keep"]); v = version(back); whole = v in ((5,) if done else (4, 5)) and b"DAMAGED" not in back and b"DID NOT" not in back and b"trap:" not in back
        if not whole: print("     cut at write", n, "found", v, back[-300:])
        cuts += 1; n += every
    step("power cut at a write of a save, %d places: the last save or the new one, whole" % cuts, whole and cuts >= 3)
    # A drive is input. The newest table is changed in ways a broken or hostile drive might show, with checksums that are
    # right, so only the checks on the table itself can catch it: each time the save before must be used, and nothing trapped.
    def hostile(name, change, both=False, **root):
        sh2.copy(good_img, kimg); rr = roots(kimg)
        for w in ((0, 1) if both else (new,)):
            r = rr[w]; files = [x for x in r["recs"] if x[3] > 0]; change(r["table"], r["recs"], files); put_root(kimg, w, r, **root)
        out = keep_run(["keep", "keeps check", "write x.txt y", "keep"])
        fine = b"trap:" not in out and b"DID NOT" not in out and b"DAMAGED" not in out
        if both: fine = fine and out.count(b"NOT SAVING: both saves") >= 2 and b"keeps: no files" in out
        else: fine = fine and b"the one before it" in out and version(out) in (3, 4)
        if not fine: print("     hostile drive:", name, out[-400:])
        return fine
    run_at = lambda rec, j=0: rec[0] + 40 + rec[1] + rec[2] + 8 * j
    def poke(t, at, fmt, v): t[at:at + struct.calcsize(fmt)] = struct.pack(fmt, v)
    bad = [("a block past the end of the drive", lambda t, a, f: poke(t, run_at(f[0]), "<Q", ((blocks + 5) << 32) | 1), {}),
           ("a run that runs off the end", lambda t, a, f: poke(t, run_at(f[0]), "<Q", ((blocks - 1) << 32) | 0xFFFFFFFF), {}),
           ("a run of no blocks", lambda t, a, f: poke(t, run_at(f[0]), "<Q", (7 << 32)), {}),
           ("one block in two files", lambda t, a, f: poke(t, run_at(f[0]), "<Q", struct.unpack("<Q", t[run_at(f[1]):run_at(f[1]) + 8])[0]), {}),
           ("a file in the table's own block", lambda t, a, f: poke(t, run_at(f[0]), "<Q", (rs[new]["runs"][0] & ~0xFFFFFFFF) | 1), {}),
           ("a size its blocks do not cover", lambda t, a, f: poke(t, f[0][0] + 8, "<Q", struct.unpack("<Q", t[f[0][0] + 8:f[0][0] + 16])[0] + 3 * 4096), {}),
           ("a size beyond anything", lambda t, a, f: poke(t, f[0][0] + 8, "<Q", 1 << 60), {}),
           ("more runs than the table has room for", lambda t, a, f: poke(t, f[0][0] + 36, "<I", 0xFFFFFFFF), {}),
           ("a path with // in it", lambda t, a, f: poke(t, f[0][0] + 40 + 6, "<B", 0x2F), {}),
           ("a path that does not start at /", lambda t, a, f: poke(t, f[0][0] + 40, "<B", 0x78), {}),
           ("a path of no letters", lambda t, a, f: poke(t, f[0][0] + 32, "<H", 0), {}),
           ("a kind of file that is none", lambda t, a, f: poke(t, f[0][0], "<H", 0x61A4), {}),
           ("a folder with blocks", lambda t, a, f: poke(t, f[0][0], "<H", 0x41ED), {}),
           ("more files than the table lists", lambda t, a, f: None, dict(count=rs[new]["count"] + 1)),
           ("a table longer than the drive", lambda t, a, f: None, dict(tlen=1 << 50)),
           ("a table shorter than its entries", lambda t, a, f: None, dict(tlen=rs[new]["tlen"] - 9)),
           ("more pieces than a root can list", lambda t, a, f: None, dict(pieces=49)),
           ("a save number no drive reaches", lambda t, a, f: None, dict(seq=1 << 63))]
    failed = [name for name, change, root in bad if not hostile(name, change, **root)]
    step("a hostile table, %d kinds: the save before is used, nothing trapped" % len(bad), not failed)
    step("both tables hostile: said so, nothing written, no trap", hostile("both", bad[0][1], both=True))
    # Plain damage. Bytes flipped in the newest table: the save before is used. Bytes flipped in a file both saves share:
    # neither is whole, and that is said. (Unlike the first format, a file that did not change is on the drive once.)
    sh2.copy(good_img, kimg)
    with open(kimg, "r+b") as f:
        for x in rs[new]["runs"]: f.seek(4096 + (x >> 32) * 4096 + random.randrange(2000)); f.write(os.urandom(3))
    out = keep_run(["keep", "keeps check", "keeps write 6", "keep"]); out2 = keep_run(["keeps check", "keep"])
    step("a damaged table is passed over for the save before, and the next save gets a new number",
         b"the one before it" in out and b"DAMAGED" not in out and version(out2) == 6 and b"trap:" not in out + out2
         and max(r["seq"] for r in roots(kimg) if r) > max(r["seq"] for r in rs))
    sh2.copy(good_img, kimg); rr = roots(kimg); named = [set(), set()]
    for w, r in enumerate(rr):
        for at, pl, ll, nr in r["recs"]:
            for j in range(nr):
                x = struct.unpack("<Q", r["table"][at + 40 + pl + ll + 8 * j:at + 48 + pl + ll + 8 * j])[0]; named[w].update(range(x >> 32, (x >> 32) + (x & 0xFFFFFFFF)))
    shared = sorted(named[0] & named[1])
    with open(kimg, "r+b") as f:
        for b in shared[:1]: f.seek(4096 + b * 4096 + random.randrange(4000)); f.write(os.urandom(3))
    out = keep_run(["keep", "keeps check", "write x.txt y", "sync", "keep accept", "write x.txt z", "sync", "keep"]); out2 = keep_run(["keep", "keeps check", "cat x.txt"])
    step("a damaged file that both saves share is left out and named, the rest loads, and nothing is saved until keep accept",
         bool(shared) and b"1 file on the drive is damaged and was left out: /root/" in out and re.search(rb"keeps: (whole, 12 files|DAMAGED: only 11 of 12 files)", out) is not None and b"sync: NOT saved" in out
         and b"going on without" in out and out.count(b"sync: saved") == 1 and b"trap:" not in out + out2
         and b"left out" not in out2 and re.search(rb"keeps: (whole, 12 files|DAMAGED: only 11 of 12 files)", out2) is not None and b"z" in out2.split(b"cat x.txt")[-1])
    out = keep_run(["keep format", "keeps write 5", "keep"]); out2 = keep_run(["keeps check", "keep"])
    step("keep format wipes it and it works again", b"keep: wiped" in out and version(out2) == 5 and b"format 2" in out2)
    blank(3)
    out = keep_run(["keeps fill 3", "keep", "keeps write 2", "keeps check"]); out2 = keep_run(["keeps check"])
    step("a full drive says ENOSPC at fsync, and takes files again once they fit", b"fsync says -1 (errno 28)" in out and b"trap:" not in out and version(out2) == 2)
    # A drive full of small holes. The save before the last must not hold on to room for ever, and a table in more pieces
    # than the root can name gets a list of its own; that list is input too.
    blank(12); out = keep_run(["keeps holes", "keep"]); left = re.search(rb"holes: (\d+) files left of", out); raw = open(kimg, "rb").read()
    heads = [raw[(2 + 2 * w) * 512:(3 + 2 * w) * 512] for w in (0, 1)]; seqs = [int.from_bytes(h[8:16], "little") for h in heads]; top = seqs.index(max(seqs)); listed = int.from_bytes(heads[top][48:56], "little")
    out2 = keep_run(["keeps holes check", "keep", "keeps write 3", "keeps holes check"]); out3 = keep_run(["keeps holes check", "keeps check"])
    fine = left is not None and (b"holes: " + left[1] + b" files left, whole") in out2 and (b"holes: " + left[1] + b" files left, whole") in out3 and version(out3) == 3 and b"trap:" not in out + out2 + out3
    if not fine: print("     holes:", out[-300:], out2[-300:], out3[-300:])
    step("a drive full of holes still saves, and the table's list is found again (%d pieces)" % listed, fine and listed > 48)
    def bad_list(name, entry=None, n=None):
        b = bytearray(raw); h = bytearray(heads[top]); x = struct.unpack("<Q", h[64:72])[0]; at = 4096 + (x >> 32) * 4096; size = (listed * 8 + 4095) // 4096 * 4096
        if int.from_bytes(h[40:48], "little") != 1: return True    # the list itself in pieces: not taken apart here
        if entry is not None: b[at + 8:at + 16] = struct.pack("<Q", entry)
        if n is not None: h[48:56] = struct.pack("<Q", n)
        h[56:64] = struct.pack("<Q", ksum(bytes(b[at:at + size]))); h[504:512] = struct.pack("<Q", ksum(bytes(h[:504]))); b[(2 + 2 * top) * 512:(3 + 2 * top) * 512] = h
        open(kimg, "wb").write(b); o = keep_run(["keep", "keeps holes check", "keep"]); ok = b"trap:" not in o and b"DID NOT" not in o and (b"the one before it" in o or b"both saves on it are damaged" in o)
        if not ok: print("     hostile list:", name, o[-300:])
        return ok
    step("a hostile list: passed over, nothing trapped", listed > 48 and all([bad_list("past the end", entry=(1 << 40) | 1), bad_list("itself", entry=(struct.unpack("<Q", heads[top][64:72])[0] & ~0xFFFFFFFF) | 1),
         bad_list("an endless run", entry=(5 << 32) | 0xFFFFFFFF), bad_list("too long", n=1 << 60), bad_list("one more", n=listed + 1)]))
    # Power cuts while the drive is full and the save before the last is let go of to make room.
    whole = True; cuts = 0
    for n in random.sample(range(20, 900), int(os.environ.get("HOLECUTS", "4"))):
        blank(12); keep_run(["keeps holes"], words="keepcut=%d" % n); o = keep_run(["keeps holes check", "keep", "keeps write 2", "keep"]); cuts += 1
        if b"trap:" in o or b"DID NOT" in o or b"damaged" in o or b"NOT SAVING" in o or b" says " in o: whole = False; print("     cut at write", n, o[-400:])
    step("power cut on a full drive, %d places: the files that are there are whole, and no save is damaged" % cuts, whole)
    # A huge drive (a file with nothing in it): only the first 16 GB are used, and nothing runs out of memory.
    blank(1 << 20); out = keep_run(["keeps write 4", "keep"]); out2 = keep_run(["keeps check"])
    step("a drive of 1 TB: the first 16 GB are used", b"16384 MiB drive, format 2" in out and version(out2) == 4 and b"trap:" not in out + out2); os.remove(kimg)
    blank(64); out = keep_run(["keeps map", "keep"]); out2 = keep_run(["keeps mapped"])
    step("a file written through a shared mapping is in the file, and there after a restart", b"keeps: map written through" in out and b"keeps: mapped file whole" in out2 and b"trap:" not in out + out2)
    # From the first format to the second: only when asked, and whole in one of the two at every write on the way.
    blank(64); kfmt = "keepfmt=1"; out = keep_run(["keeps write 7", "write note.txt from the old format", "sync", "keep"]); kfmt = ""
    old_img = kimg + ".old"; sh2.copy(kimg, old_img)
    out2 = keep_run(["keep", "keeps check", "keeps write 8", "keep"])
    step("a drive in the first format stays in it until asked", b"format 2" not in out + out2 and b"room for" in out2 and version(out2) == 7 and b"keeps: wrote 8" in out2 and open(kimg, "rb").read(8) == b"BLODKEP1")
    sh2.copy(old_img, kimg); out = keep_run(["keep upgrade", "keep", "keeps check", "keeps write 9", "keeps write 10", "keep"]); out2 = keep_run(["keeps check", "cat note.txt", "keep", "keep upgrade"])
    step("keep upgrade moves it, and the files with it", b"upgraded to format 2" in out and version(out) == 7 and version(out2) == 10 and b"from the old format" in out2
         and b"format 2" in out2 and b"already has the new format" in out2 and open(kimg, "rb").read(8) == b"BLODKEP2")
    cuts = 0; n = 1; whole = True
    while whole and n < 400:
        sh2.copy(old_img, kimg); out = keep_run(["keep upgrade"], words="keepcut=%d" % n)
        if b"DID NOT ANSWER" not in out: break
        back = keep_run(["keeps check", "cat note.txt", "keep"]); whole = version(back) == 7 and b"from the old format" in back and b"DAMAGED" not in back and b"DID NOT" not in back and b"trap:" not in back and b"NOT SAVING" not in back
        if not whole: print("     cut at write", n, "of the upgrade:", back[-300:])
        cuts += 1; n += every
    step("power cut at a write of the upgrade, %d places: whole in one format or the other" % cuts, whole and cuts >= 3)
    # Writes through a mapping are on the drive once fsync, msync or sync said so, with the plug pulled at some moment.
    lost = []
    for how in ("fsync", "msync", "sync"):
        blank(32); last = 0
        for i in range(3):
            o = keep_run(["maps check"], kill=("maps sync " + how, b"maps: synced", .2 + random.random() * .5)); m = re.search(rb"maps: has (\d+) to", o)
            if not m or int(m[1]) < last or b"trap:" in o: lost.append((how, i, last, o[-200:]))
            last = max([last] + [int(x) for x in re.findall(rb"maps: synced (\d+)\r", o)])
        o = keep_run(["maps check"]); m = re.search(rb"maps: has (\d+) to", o)
        if not m or int(m[1]) < last or last < 2: lost.append((how, "end", last, o[-200:]))
    if lost: print("     mapped writes lost:", lost)
    step("writes through a mapping are kept once fsync, msync or sync said so", not lost)
    # The model: files changed one system call at a time, the plug pulled at a random moment, and what comes back must be
    # the result of some step, not earlier than the last sync the program reported.
    rounds = 0
    for seed in range(1, 1 + int(os.environ.get("MODELS", "3"))):
        blank(64); out = keep_run([], kill=("model run %d" % seed, b"model: synced 33", .3 + random.random() * 2.5))
        synced = [int(x) for x in re.findall(rb"model: synced (\d+)", out)]
        back = keep_run(["model check %d %d" % (seed, (max(synced) if synced else 0) + 30000), "keep"]); m = re.search(rb"model: state of step (\d+) to (\d+)", back)
        if synced and m and int(m[2]) >= max(synced) and b"trap:" not in back and b"DID NOT" not in back: rounds += 1
        else: print("     model, seed", seed, "synced", synced[-2:], back[-300:]); break
    step("the model, %d runs cut at a random moment: what comes back is a step at or after the last sync" % rounds, rounds == int(os.environ.get("MODELS", "3")))
    # ---- More than one name for a file, on the drive (docs/links.md) ----
    blank(64); out = keep_run(["keeps write 3", "keep"]); plain_img = kimg + ".plain"; sh2.copy(kimg, plain_img)
    step("a drive with no second names on it keeps the superblock older kernels read", open(kimg, "rb").read(8) == b"BLODKEP2" and b"format 2, " in out and b"with names" not in out)
    out = keep_run(["lkeep make", "keep"]); made_img = kimg + ".made"; sh2.copy(kimg, made_img)
    out2 = keep_run(["lkeep check", "lkeep whole", "keeps check", "keep", "keeps write 4"]); names_img = kimg + ".names"; sh2.copy(kimg, names_img)
    step("names made in kept folders are there after a restart, as names of one file: three for one file, one for a file made under /tmp, one for a file of the disk image, one the image has for another file",
         b"lkeep: made" in out and b"with names" in out and b"lkeep: all names there, each file one file" in out2 and b"lkeep: whole, 3 1 2 names and the fourth" in out2 and version(out2) == 3
         and open(kimg, "rb").read(8) == b"BLODKEP3" and b"trap:" not in out + out2)
    out = keep_run(["lkeep step2", "keep"]); out2 = keep_run(["lkeep check2", "keeps check", "keep"])
    step("the name a file was saved under is removed: the others keep the file, and only what was written is written again",
         b"lkeep: step 2 made" in out and re.search(rb"wrote (4|8|12) KiB", out.split(b"step 2 made")[-1]) is not None and b"the first name is gone, the others hold the new text" in out2 and version(out2) == 4 and b"trap:" not in out + out2)
    blank(64); out = keep_run(["lkeep big", "keep", "lkeep big2", "keep"]); out2 = keep_run(["lkeep big3", "keep"])
    step("a big file loses the name it was saved under: its bytes are not written again, and it is there under the other",
         b"big has 2 names, the first there, 1048576 bytes" in out and b"big has 1 names, the first gone, 1048576 bytes" in out and re.search(rb"wrote (4|8) KiB", out.split(b"first gone")[-1]) is not None
         and b"big has 1 names, the first gone, 1048576 bytes" in out2 and b"trap:" not in out + out2)
    # A power cut at every write of the first save that has names, which is also the save that changes the superblock.
    def cut_all(base, cmd, fine, what):
        cuts = 0; n = 1; whole = True
        while whole and n < 200:
            sh2.copy(base, kimg); out = keep_run([cmd], words="keepcut=%d" % n)
            if b"DID NOT ANSWER" not in out: break
            back = keep_run(["lkeep whole", "lkeep check", "lkeep check2", "keeps check", "keep"])
            whole = b"lkeep: whole" in back and fine(back) and b"DAMAGED" not in back and b"DID NOT" not in back and b"trap:" not in back and b"NOT SAVING" not in back and b"the one before" not in back
            if not whole: print("     cut at write", n, "of", cmd, ":", back[-500:])
            cuts += 1; n += 1
        step("power cut at every write of %s, %d places: every name leads to its file, and the files are whole" % (what, cuts), whole and cuts >= 2)
    cut_all(plain_img, "lkeep make", lambda b: version(b) == 3 and (b"lkeep: whole, 0 0 1 names\r" in b or b"all names there" in b), "the first save with names")
    cut_all(made_img, "lkeep step2", lambda b: version(b) == 3 and (b"all names there" in b or b"the first name is gone" in b), "a save that drops the name a file was saved under")
    # Name records in a hostile table, with checksums that are right: the save before is used, and nothing trapped.
    rn = roots(names_img); newn = 0 if rn[0]["seq"] > rn[1]["seq"] else 1
    def path_of(t, rec): return bytes(t[rec[0] + 40:rec[0] + 40 + rec[1]])
    def names_of(t, recs): return [x for x in recs if struct.unpack("<Q", t[x[0]:x[0] + 8])[0] & 0xF000 == 0x1000]
    def name_rec(t, recs, path): return [x for x in names_of(t, recs) if path_of(t, x) == path][0]
    def put_text(t, at, text): t[at:at + len(text)] = text
    def hostile_names(name, change):
        sh2.copy(names_img, kimg); rr = roots(kimg); r = rr[newn]; change(r["table"], r["recs"]); put_root(kimg, newn, r)
        out = keep_run(["keep", "keeps check", "lkeep whole", "lkeep check", "write x.txt y", "keep"])
        fine = b"trap:" not in out and b"DID NOT" not in out and b"DAMAGED" not in out and b"the one before it" in out and version(out) == 3 and b"all names there" in out
        if not fine: print("     hostile names:", name, out[-500:])
        return fine
    step("the drive for the hostile tables has five name records in its newest save", len(names_of(rn[newn]["table"], rn[newn]["recs"])) == 5)
    badn = [("a name for a file that is not in the table", lambda t, a: put_text(t, name_rec(t, a, b"/root/lk/b")[0] + 40 + 10 + 9, b"q")),
            ("two names the same", lambda t, a: put_text(t, name_rec(t, a, b"/root/lk/h")[0] + 40, b"/root/lk/b")),
            ("a name that a file of the table has", lambda t, a: put_text(t, name_rec(t, a, b"/root/lk/b")[0] + 40, b"/root/lk/d")),
            ("a name for what is itself a name", lambda t, a: put_text(t, name_rec(t, a, b"/root/lk/h")[0] + 40 + 10, b"/root/lk/b")),
            ("a name with a size", lambda t, a: poke(t, name_rec(t, a, b"/root/lk/b")[0] + 8, "<Q", 4096)),
            ("a name with blocks", lambda t, a: poke(t, name_rec(t, a, b"/root/lk/b")[0] + 36, "<I", 1)),
            ("a name for nothing", lambda t, a: poke(t, name_rec(t, a, b"/root/lk/b")[0] + 34, "<H", 0)),
            ("a name that does not start at /", lambda t, a: put_text(t, name_rec(t, a, b"/root/lk/b")[0] + 40, b"x")),
            ("a file after the names", lambda t, a: poke(t, names_of(t, a)[-1][0], "<H", 0x81A4)),
            ("a folder after the names", lambda t, a: poke(t, names_of(t, a)[-1][0], "<H", 0x41ED))]
    failed = [name for name, change in badn if not hostile_names(name, change)]
    step("name records in a hostile table, %d kinds: the save before is used, nothing trapped" % len(badn), not failed)
    def put_super(img, magic, feats=None):
        with open(img, "r+b") as f:
            s = bytearray(f.read(512)); s[:8] = magic
            if feats is None: s[24:32] = struct.pack("<Q", ksum(bytes(s[:24]))); s[32:40] = bytes(8)
            else: s[24:32] = struct.pack("<Q", feats); s[32:40] = struct.pack("<Q", ksum(bytes(s[:32])))
            f.seek(0); f.write(s)
    sh2.copy(names_img, kimg); put_super(kimg, b"BLODKEP2"); was = open(kimg, "rb").read(); out = keep_run(["keep", "lkeep whole", "write x.txt y", "sync", "keep"])
    step("name records on a drive whose superblock does not allow them: damage, said so, nothing written, no trap",
         out.count(b"NOT SAVING: both saves") >= 2 and b"sync: NOT saved" in out and b"trap:" not in out and b"DID NOT" not in out and open(kimg, "rb").read() == was)
    sh2.copy(names_img, kimg); put_super(kimg, b"BLODKEP3", 7); was = open(kimg, "rb").read(); out = keep_run(["keep", "write x.txt y", "sync", "keep"])
    step("a drive with a feature this kernel does not know is refused, and not written to",
         out.count(b"written by a newer BloodOS") >= 2 and b"sync: NOT saved" in out and b"trap:" not in out and b"DID NOT" not in out and open(kimg, "rb").read() == was)
    sh2.copy(names_img, kimg); put_super(kimg, b"BLODKEP3", 1); was = open(kimg, "rb").read(); out = keep_run(["keep", "write x.txt y", "sync", "keep"])
    step("a name of a symbolic link on a drive that allows names of plain files only: damage, said so, nothing written",
         open(names_img, "rb").read(32)[24:32] == struct.pack("<Q", 3) and out.count(b"NOT SAVING: both saves") >= 2 and b"sync: NOT saved" in out and b"trap:" not in out and b"DID NOT" not in out and open(kimg, "rb").read() == was)
    sh2.copy(names_img, kimg); put_super(kimg, b"BLODKEP3", 0); out = keep_run(["keep", "keeps check", "write x.txt y", "keep"])
    step("a later superblock that allows no names, over a table with names: damage, no trap", out.count(b"NOT SAVING: both saves") >= 2 and b"trap:" not in out and b"DID NOT" not in out)
    # Damaged bytes in a file with several names, in blocks both saves share: the file and its names are left out and told.
    sh2.copy(names_img, kimg); r = rn[newn]; rec = [x for x in r["recs"] if path_of(r["table"], x) == b"/root/lk/a"][0]
    x = struct.unpack("<Q", r["table"][rec[0] + 40 + rec[1] + rec[2]:rec[0] + 48 + rec[1] + rec[2]])[0]
    with open(kimg, "r+b") as f: f.seek(4096 + (x >> 32) * 4096 + 5); f.write(b"\xff\xfe\xfd")
    out = keep_run(["keep", "lkeep whole", "keeps check", "write x.txt y", "sync", "keep accept", "write x.txt z", "sync", "keep"]); out2 = keep_run(["keep", "lkeep whole", "keeps check", "cat x.txt"])
    step("a damaged file with four names is left out with all of them and that is said; the rest loads; nothing is saved until keep accept",
         b"1 file on the drive is damaged and was left out: /root/lk/a (and 3 other names of the same)" in out and b"lkeep: whole, 0 1 2 names\r" in out and version(out) == 4 and b"sync: NOT saved" in out
         and b"going on without" in out and out.count(b"sync: saved") == 1 and b"trap:" not in out + out2 and b"left out" not in out2 and b"lkeep: whole, 0 1 2 names\r" in out2 and version(out2) == 4 and b"z" in out2.split(b"cat x.txt")[-1])
    # The first format cannot write a second name down: there the old rule holds, and a save that would need one is refused with the reason.
    blank(64); kfmt = "keepfmt=1"; out = keep_run(["links edges old", "lkeep try", "keep"]); kfmt = ""
    step("a drive in the first format: names only under /tmp and /dev/shm, as before, and `keep` says why",
         b"links: edges old 6 of 6 right" in out and b"link outside /tmp says -1 (errno 1)" in out and b"lkeep: sync says 0" in out and b"Old format:" in out and b"trap:" not in out)
    blank(64); out = keep_run(["links edges", "lkeep make", "keep format old", "write x.txt y", "sync", "keep", "keep upgrade"]); out2 = keep_run(["keep", "lkeep whole"])
    step("names made, then the drive wiped into the first format: the save is refused and says why, and so is the upgrade",
         b"links: edges 6 of 6 right" in out and b"lkeep: made" in out and b"has more than one name, and the old format cannot keep that" in out and b"sync: NOT saved" in out and b"not upgraded: some file outside /tmp has more than one name" in out
         and b"nothing saved yet" in out2 and b"trap:" not in out + out2)
    blank(256); out = keep_run(["hello", "lkeep full", "keep"], secs=LONG); out2 = keep_run(["hello", "lkeep full2", "keep"], secs=LONG)
    m = re.search(rb"lkeep: full at (\d+) files, (\d+) with two names, fsync 0", out); m2 = re.search(rb"lkeep: back (\d+) files, (\d+) with two names", out2)
    step("memory full of long names: saved all the same, and all of it back on the same machine",
         m and m2 and int(m[1]) > 1000 and int(m[2]) > 100 and m.groups() == m2.groups() and b"trap:" not in out + out2 and b"NOT SAVING" not in out2)
    # ---- A big file is saved piece by piece (docs/pieces.md): only the pieces that changed ----
    def kib(log, after): m = re.search(rb"wrote (\d+) KiB", log.split(after)[-1]); return int(m[1]) if m else -1
    big = "pieces=8k" not in PIECES      # what one piece costs depends on its size: 2 MB, or 8 KB under PIECES=8k
    lo, hi = (2048, 2064) if big else (8, 64)
    blank(64); out = keep_run(["kp make 20", "sync", "kp append", "keep", "kp poke 5000000", "keep", "kp poke 100", "keep", "kp check"], words="keepcheck"); out2 = keep_run(["kp check", "keep"], words="keepcheck")
    step("4 KB appended to a file of 20 MB writes a few blocks, a change in its middle one piece, and it is whole after a restart",
         0 < kib(out, b"appended 4 KB") <= 16 and lo <= kib(out, b"poke 5000000") <= hi and lo <= kib(out, b"poke 100\r") <= hi and out.count(b"kp: whole, 20975616 bytes") == 1
         and b"kp: whole, 20975616 bytes" in out2 and b"keepcheck:" not in out + out2 and b"trap:" not in out + out2)
    # Changes of every kind at random places (writes, cuts, shared mappings that go at once, stay over saves, or are a child's),
    # with the read-back switch on: a change the save did not notice stops it there. With 2 MB pieces and with 8 KB.
    bad = []
    for seed, words in ((1, "keepcheck"), (2, "keepcheck pieces=8k"), (3, "keepcheck")):
        blank(64); out = keep_run(["kp make 5", "kp rand %d 300" % seed, "keep"], words=words); out2 = keep_run(["kp check", "keep"], words=words.replace("keepcheck", ""))
        if b"kp: rand %d done" % seed not in out or b"kp: whole" not in out2 or b"keepcheck:" in out + out2 or b"trap:" in out + out2 or b"left out" in out2: bad.append((seed, words, out[-300:], out2[-300:]))
    if bad: print("     pieces on the drive:", bad)
    step("random changes to a file of many pieces, every save checked against memory: whole after a restart, 3 runs", not bad)
    # Four files at once, with renames, removals and copies between them: run to the end, and with the plug pulled at some moment.
    # What is there afterwards must be one of the states the work went through, and none older than the last sync.
    bad = []
    for seed, words, pull in ((1, "keepcheck", 0), (2, "keepcheck pieces=8k", 0), (3, "", 1), (4, "", 1), (5, "pieces=8k", 1)):
        blank(64); work = "/root/kr %d %d" % (seed, 3000 if pull else 700)
        out = keep_run([] if pull else ["kr run " + work, "keep"], words=words, kill=("kr run " + work, b"synced ", .5 + random.random() * 3) if pull else None)
        out2 = keep_run(["kr check " + work, "keep"], words=words.replace("keepcheck", "")); said = re.findall(rb"synced (\d+)\r", out); m = re.search(rb"the files match (-?\d+) to (-?\d+)", out2)
        if not said or not m or int(m[2]) < int(said[-1]) or int(m[1]) < 0 or not (pull or b"kr: done" in out) or b"trap:" in out + out2 or b"keepcheck:" in out or b"left out" in out2: bad.append((seed, words, pull, out[-300:], out2[-400:]))
    if bad: print("     four files:", bad)
    step("random work on four files of many pieces, two runs whole and three with the plug pulled: after a restart they are at one state of it, none older than the last sync", not bad)
    # A power cut at every write of a save that writes one piece of a file of four.
    blank(64); keep_run(["kp make 8", "sync"]); piece_img = kimg + ".piece"; sh2.copy(kimg, piece_img); cuts = 0; n = 1; whole = True
    while whole and n < 60:
        sh2.copy(piece_img, kimg); out = keep_run(["kp poke 3000000"], words="keepcut=%d" % n)
        if b"DID NOT ANSWER" not in out: break
        back = keep_run(["kp check", "keep"]); whole = b"kp: whole, 8388608 bytes" in back and b"left out" not in back and b"NOT SAVING" not in back and b"the one before" not in back and b"trap:" not in back
        if not whole: print("     cut at write", n, "of a one-piece save:", back[-400:])
        cuts += 1; n += 1
    step("power cut at every write of a save that writes one piece of four, %d places: the file is whole, old or new" % cuts, whole and cuts >= 2)
    # A save that does not fit: nine pieces changed at once on a drive with room for two. Nothing of it may count as written:
    # once the file is small enough to fit, what comes back after a restart is the file as it then was.
    with open(kimg, "wb") as f: f.truncate(26 << 20)
    out = keep_run(["kp make 20", "sync", "kp spread 9", "kp spread 9", "keep", "kp make 3", "kp spread 1", "keep"], words="keepcheck"); out2 = keep_run(["kp check", "keep"])
    step("a save of nine pieces that does not fit is refused whole, twice; later saves write what it left, and the file is whole after a restart",
         out.count(b"kp: spread over 9 pieces, sync says %d" % (28 if big else 0)) == 2 and b"kp: spread over 1 pieces, sync says 0" in out and b"kp: whole, 3145728 bytes" in out2 and b"keepcheck:" not in out and b"trap:" not in out + out2 and b"left out" not in out2)
    os.remove(piece_img)
    blank(64); out = keep_run(["adduser ann", "adduser bob", "adduser eve", "addgroup house", "adduser ann house", "adduser bob house", "grp keep"], words="keepcheck"); out2 = keep_run(["grp kept", "grp in ann house", "grp share", "keep"], words="keepcheck")
    step("a shared folder, its group, its set-group bit and who is in the group are there after a restart",
         b"grp: shared folder made and synced" in out and b"grp: the shared folder is as it was" in out2 and b"grp: ann is in house" in out2 and b"grp: 7 of 7 right" in out2 and b"keepcheck:" not in out + out2 and b"trap:" not in out + out2)
    # ---- Users on the keep drive (docs/users.md) ----
    blank(64); out = keep_run(["adduser ann", "who break second0", "sync"]); out2 = keep_run(["who sound", "who is ann", "who is toor", "who break big", "sync", "keep"]); out3 = keep_run(["who sound", "who mend", "who sound", "keep"])
    step("a user is there after a restart; a second root and a file of 13 MB on the drive keep nobody out, and nothing traps",
         b"adduser: ann is user 1000" in out and b"and root is the only user 0 (4 users)" in out2 and b"who: ann is user 1000" in out2 and b"who: no toor" in out2
         and out3.count(b"who: root, sshd and nobody are as they must be") == 2 and b"who: mended: yes" in out3 and b"NOT SAVING" not in out3 and b"trap:" not in out + out2 + out3)
    blank(64); keep_run(["adduser ann", "sync"]); bad = []
    for i in range(3):
        out = keep_run([], kill=("who churn", b"who: churned 6", .2 + random.random())); back = keep_run(["who sound", "who count", "who is ann"])
        if b"and root is the only user 0" not in back or re.search(rb"who: (4|5) users", back) is None or b"who: ann is user 1000" not in back or b"trap:" in back or b"left out" in back: bad.append(back[-300:])
    if bad: print("     users, plug pulled:", bad)
    step("the plug pulled while /etc/passwd is replaced again and again, 3 times: it is one of the two, and sound", not bad)
    # The model again, where a step may also give a file a second name or take a name away, and some names are under /tmp.
    rounds = 0
    for seed in range(1, 1 + int(os.environ.get("MODELS", "3"))):
        blank(64); out = keep_run([], kill=("model lrun %d" % seed, b"model: synced 33", .3 + random.random() * 2.5))
        synced = [int(x) for x in re.findall(rb"model: synced (\d+)", out)]
        back = keep_run(["model lcheck %d %d" % (seed, (max(synced) if synced else 0) + 30000), "keep"]); m = re.search(rb"model: state of step (\d+) to (\d+)", back)
        if synced and m and int(m[2]) >= max(synced) and b"trap:" not in back and b"DID NOT" not in back: rounds += 1
        else: print("     model with names, seed", seed, "synced", synced[-2:], back[-400:]); break
    step("the model with link and unlink among its steps, %d runs cut at a random moment: what comes back is a step at or after the last sync" % rounds, rounds == int(os.environ.get("MODELS", "3")))
    for f in (plain_img, made_img, names_img):
        if os.path.exists(f): os.remove(f)
    for f in (kimg, good_img, old_img):
        if os.path.exists(f): os.remove(f)
    good &= kept_ok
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
        def ssh(c, key, cmd, feed=None, who="root"):
            a = ["ssh", "-p", str(sshp), "-i", f"build/t/ssh/{key}", "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null", "-o", "IdentitiesOnly=yes",
                 "-o", "BatchMode=yes", "-o", "ConnectTimeout=90", "-o", "LogLevel=ERROR", who + "@127.0.0.1", cmd]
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
        def user_ssh(c):
            # A made user signs in with a key of its own folder, and is nobody more than that; a link to nowhere for /etc/passwd keeps root in.
            a = ssh(c, "ok", "mkdir /home/sue/.ssh && cp /root/.ssh/authorized_keys /home/sue/.ssh/ && chown -R sue:sue /home/sue/.ssh && chmod 700 /home/sue/.ssh")
            b = ssh(c, "ok", "whoami; pwd; adduser eve >/dev/null 2>&1 || echo refused; cat /root/.ssh/authorized_keys 2>/dev/null || echo closed", who="sue")
            d = ssh(c, "ok", "mv /etc/passwd /etc/kept; ln -s /nowhere /etc/passwd"); e = ssh(c, "ok", "echo still in; rm /etc/passwd; mv /etc/kept /etc/passwd")
            good = a[0] == 0 and b == (0, b"sue\n/home/sue\nrefused\nclosed\n") and d[0] == 0 and e == (0, b"still in\n")
            if not good: print("     ssh as sue said:", a, b, d, e)
            c.sendall(b"ps\r"); return good
        ssh_steps = [("ps", b"/usr/sbin/sshd"), ("start-sshd", b"/usr/sbin/sshd", over_ssh, b"already running"), ("adduser sue", b"adduser: sue is user"), ("id sue", b"/usr/sbin/sshd", user_ssh, b"(sue)"), ("bash -c 'deluser sue; rm -r /home/sue /etc/passwd /etc/group'", b"sue is gone"), ("kill all", b""), ("hello", b"hello from a Linux program"), ("ps", b"nothing is running")]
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
    # A real ps, run from a shell: it reads /proc/PID/stat and cmdline. And node starting a child and reading what it says.
    daily += [("bash -c 'sleep 30 & sleep 1; ps | grep -c \"^ *$! .*sleep 30\"; tr \"\\0\" \" \" < /proc/$!/cmdline; echo; kill $!'", b"1\r\nsleep 30 \r\n")]
    if b"/bin/node" in head: daily += [("node -e 'console.log(require(\"child_process\").execSync(\"echo from-a-child\").toString().trim() + \"!\")'", b"from-a-child!\r\n")]
    # Python's multiprocessing: queues and pools, which want /dev/shm and a second name for a file there.
    if b"/bin/python3" in head: daily += [("python3 -c 'exec(\"import multiprocessing as m\\ndef f(x): return abs(x)\\nc = m.get_context(\\\"fork\\\"); q = c.Queue(); k = [c.Process(target=lambda i=i: q.put(i)) for i in range(6)]\\n[x.start() for x in k]; s = sum(q.get(timeout=9) for _ in k); [x.join() for x in k]\\nwith c.Pool(8) as p: print(\\\"POOL\\\", sum(p.map(f, range(-5000, 0))), s)\")'", b"POOL 12502500 15\r\n")]
    # SQLite in its write-ahead mode: it shares a file between connections through a writable mapping, and asks about locks.
    if b"/bin/python3" in head: daily += [("python3 -c 'import sqlite3; c = sqlite3.connect(\"/root/w.db\"); m = c.execute(\"pragma journal_mode=wal\").fetchone()[0]; c.execute(\"create table t(x)\"); [c.execute(\"insert into t values(?)\", (i,)) for i in range(500)]; c.commit(); d = sqlite3.connect(\"/root/w.db\"); print(m, *d.execute(\"select count(*), sum(x) from t\").fetchone())'", b"wal 500 124750\r\n")]
    # Three processes writing one SQLite database at once: the locks between them decide whether all 900 rows arrive.
    if b"/bin/python3" in head: daily += [("python3 -c 'exec(\"import sqlite3, os\\nc = sqlite3.connect(\\\"/root/l.db\\\"); c.execute(\\\"pragma journal_mode=wal\\\"); c.execute(\\\"create table t(x)\\\"); c.commit(); c.close()\\nkids = []\\nfor w in range(3):\\n  k = os.fork()\\n  if k == 0:\\n    d = sqlite3.connect(\\\"/root/l.db\\\", timeout=120)\\n    for i in range(300):\\n      d.execute(\\\"insert into t values(?)\\\", (w * 1000 + i,)); d.commit()\\n    os._exit(0)\\n  kids.append(k)\\nbad = sum(os.waitpid(k, 0)[1] != 0 for k in kids)\\nprint(\\\"writers:\\\", sqlite3.connect(\\\"/root/l.db\\\").execute(\\\"select count(*), count(distinct x) from t\\\").fetchone(), bad)\")'", b"writers: (900, 900) 0\r\n")]
    # The everyday commands about the machine, from a shell: df with the real size, free, uptime, top seeing a busy program, timeout stopping one.
    if b"/bin/top" in head and b"/bin/timeout" in head:
        daily += [("bash -c 'exec 2>/dev/null; m=$(df -m / | tail -1 | tr -s \" \" | cut -d\" \" -f2); [ $m -gt 500 ] && echo -n df-right; (while :; do :; done) & sleep 2; echo -n \" $(free | grep -c Mem:) $(uptime | grep -c load) $(top -b -n 1 | grep -cE \" ([5-9][0-9]|100)% bash\") \"; kill $!; timeout 1 sleep 9; echo stopped=$?'",
                   b"df-right 1 1 1 stopped=143\r\n")]
    # /proc/PID: exe, fd and maps for the same user and root; for anyone else only what ps needs.
    if b"/bin/python3" in head: daily += [('bash -c \'sleep 30 & p=$!; sleep 1; readlink /proc/$p/exe; ls /proc/$p/fd | tr "\\n" " "; python3 -c "exec(\\"import os\\\\nos.setuid(65534)\\\\nr = []\\\\nfor f in [\\\\\\"exe\\\\\\", \\\\\\"fd\\\\\\", \\\\\\"maps\\\\\\", \\\\\\"stat\\\\\\"]:\\\\n  try:\\\\n    (os.readlink if f == \\\\\\"exe\\\\\\" else os.listdir if f == \\\\\\"fd\\\\\\" else lambda x: open(x).read(9))(\\\\\\"/proc/$p/\\\\\\" + f); r.append(f + \\\\\\":open\\\\\\")\\\\n  except OSError as e: r.append(f + \\\\\\":no\\\\\\")\\\\nprint(\\\\\\"others:\\\\\\", \\\\\\" \\\\\\".join(r))\\")"; kill $p\'', b"/bin/busybox\r\n0 1 2 others: exe:no fd:no maps:no stat:open\r\n")]
    # `services` and `service` from a shell, as someone signed in over ssh has them: the same answers as at the prompt, and only for root.
    if b"/bin/service" in head and b"/bin/python3" in head:
        daily += [("bash -c 'service nothere stop; service sshd dance; services | grep -c sshd; python3 -c \"import os; os.setuid(65534); os.system(\\\"service sshd stop\\\")\" 2>/dev/null'",
                   b"no such service: nothere (services lists them)\r\nusage: service NAME stop, start or restart\r\n1\r\nservice: only root may do this\r\n")]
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
                  ("bash -c 'tmux kill-server; awk \"NR>1 && \\$1-p>3 {bad++} {p=\\$1} END {print (NR>3 ? \\\"gaps\\\" : \\\"short\\\"), bad+0}\" /root/clock; cat /root/clock; date +%s'", b"gaps 0"),
                  # Keys typed while a program runs, and not read by it, go to the prompt afterwards.
                  ("bash -c 'sleep 3'", b"hello from a Linux program", b"hello\r", b"sleep 3"),
                  # A terminal's own answers are not typing, and Ctrl-C throws away what was typed before it.
                  ("bash -c 'sleep 3; :'", b"\nclean\r", b"\x1b[I\x1b[24;80Recho cl\x1b[O\x1b]11;rgb:0/0/0\x07ean\r", b"sleep 3"),
                  ("bash -c 'sleep 4; :'", b"\nright\r", b"echo wrong \x03echo right\r", b"sleep 4"),
                  # A user made from a shell, known to the tools by name, and kept out of what is root's (docs/users.md).
                  ("bash -c 'adduser zed | cut -c1-17; id zed | cut -d\" \" -f1 | tr -d 0-9'", b"adduser: zed is u\r\nuid=(zed)"),
                  ("bash -c 'su zed -c \"whoami; cd; pwd; touch /etc/x || echo kept out\" 2>/dev/null | tr \"\\n\" \" \"; echo and back as $(whoami)'", b"zed /home/zed kept out and back as root"),
                  ("bash -c 'ls -ld /home/zed | cut -c1-10; deluser zed | cut -c1-20; id zed 2>&1'", b"drwxr-x---\r\ndeluser: zed is gone\r\nid: unknown user zed"),
                  # Groups from a shell: su gives a user the groups the file lists, and a shared folder is shared by them only.
                  ("bash -c 'adduser pat >/dev/null; adduser sam >/dev/null; addgroup crew | cut -c1-17; adduser pat crew >/dev/null; mkdir /home/crew; chgrp crew /home/crew; chmod 2770 /home/crew; su pat -c \"id -Gn; echo hi > /home/crew/note\"; su sam -c \"cat /home/crew/note\" 2>&1 | cut -c1-9; adduser sam crew >/dev/null; su sam -c \"cat /home/crew/note\"; ls -l /home/crew/note | cut -d\" \" -f1'", b"addgroup: crew is\r\npat crew\r\ncat: can'\r\nhi\r\n-rw-r--r--"),
                  ("claude --version", b"(Claude Code)"), ("claude --help", b"Usage: claude"), ("claude auth status", b'"loggedIn": false')], shots)
print("ALL PASS" if good else "FAILED"); sys.exit(not good)
