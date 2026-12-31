#!/usr/bin/env python3
"""Boots BloodOS in QEMU three ways (BIOS, UEFI, with a disk of Linux programs), types at the shell, checks the answers."""
import subprocess, sys, time, os, socket, tempfile
PROMPT = b"blood> \x1b[0m"
# ACCEL=kvm ./test.py runs everything with hardware acceleration instead of plain emulation.
ACCEL = ["-accel", "kvm", "-cpu", "host"] if os.environ.get("ACCEL") == "kvm" else ["-cpu", "max"]

def boot(name, args, mem, steps, shots=None, keyboard=False):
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
        for ch in line.encode() + b"\r": c.sendall(bytes([ch])); time.sleep(.003)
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
for prog in ("hello", "threads", "hostile", "files", "flood", "events"):
    for flags in (["-static"], []):
        if subprocess.run(["cc", "-O2", *flags, f"programs/{prog}.c", "-o", f"build/t/{prog}", "-lpthread", "-lm"], capture_output=True).returncode == 0:
            specs.append(f"/bin/{prog}=build/t/{prog}"); break
if len(specs) == 6:
    subprocess.run(["./mkimage.py", "build/test-disk.img", *specs], check=True, stdout=subprocess.DEVNULL)
    good &= boot("LINUX", ["-kernel", "build/bloodos.bin", "-initrd", "build/test-disk.img"], "512",
                 [("hello", b"hello from a Linux program! kernel=Linux"), ("threads", b"counter=1200000 (want 1200000) joined=15"), ("events", b"events: all good"),
                  ("hostile", b"hostile: 35/35 refused"), ("hostile jump", b"crashed: fault 14"), ("hello", b"hello from a Linux program!"),
                  ("files make", b"files: made"), ("files check", b"files: persisted and removed"), ("df", b"disk: 0 KiB used of"),
                  ("write n.txt shared", b""), ("files read /root/n.txt", b"holds [shared]"),
                  ("trap", b"clotted, and restarted"), ("df", b"disk: 0 KiB used of"), ("files make", b"files: made"), ("files check", b"files: persisted and removed"),
                  ("flood", b"yyyy", 1.5), ("sleep-forever", b"not a command"), ("selftest", b"SELFTEST PASS"), ("mem", b"heap: ")])
else:
    print("LINUX\n   skipped: no C compiler")
if os.path.exists("disk.img") and b"/bin/claude" in open("disk.img", "rb").read(1 << 16):
    good &= boot("CLAUDE", ["-kernel", "build/bloodos.bin", "-initrd", "disk.img"], "2G",
                 [("claude --version", b"(Claude Code)"), ("claude --help", b"Usage: claude"), ("claude auth status", b'"loggedIn": false')], shots)
print("ALL PASS" if good else "FAILED"); sys.exit(not good)
