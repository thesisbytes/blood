#!/usr/bin/env python3
"""./run.py IMAGE MEM 'command' ... : boot BloodOS with a disk image, type commands, print the session."""
import subprocess, sys, time, socket, tempfile, os
def session(img, mem, cmds, secs=60, shot=None):
    d = tempfile.mkdtemp(); s = d + "/s"; m = d + "/m"
    p = subprocess.Popen(["qemu-system-x86_64", "-cpu", "max", "-m", mem] + (["-cdrom", img] if img.endswith(".iso") else ["-kernel", "build/bloodos.bin", "-initrd", img]) + ["-display", "none", "-no-reboot",
        "-serial", f"unix:{s},server=on,wait=off", "-monitor", f"unix:{m},server=on,wait=off"], stderr=subprocess.DEVNULL)
    for _ in range(100):
        try: c = socket.socket(socket.AF_UNIX); c.connect(s); break
        except OSError: time.sleep(.1)
    mon = socket.socket(socket.AF_UNIX); mon.connect(m); c.settimeout(.2); log = b""
    def wait():
        nonlocal log; start = len(log); end = time.time() + secs
        while time.time() < end:
            try: log += c.recv(65536)
            except socket.timeout: pass
            if b"blood> \x1b[0m" in log[start:]: return True
        return False
    ok = wait()
    for x in cmds:
        if not ok: break
        for ch in x.encode() + b"\r": c.sendall(bytes([ch])); time.sleep(.004)
        t = time.time(); ok = wait(); log += b"   [%.1fs]" % (time.time() - t)
    if shot: mon.sendall(f"screendump {shot}\n".encode()); time.sleep(1)
    p.kill(); p.wait(); return ok, log.decode("utf8", "replace").replace("\r", "")
if __name__ == "__main__":
    ok, log = session(sys.argv[1], sys.argv[2], sys.argv[3:], int(os.environ.get("SECS", 60)), os.environ.get("SHOT"))
    i = log.find("blood> "); print(log[i:] if i >= 0 else log); print("\nOK" if ok else "\nTIMED OUT")
