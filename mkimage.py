#!/usr/bin/env python3
"""Packs Linux programs into a disk image for BloodOS: ./mkimage.py OUT /bin/name=file ...
Shared libraries a program needs are found with ldd and added at the paths it expects."""
import sys, os, re, struct, subprocess
out, files, dirs, links = sys.argv[1], {}, {"/", "/root", "/tmp", "/proc", "/dev"}, {}
for spec in sys.argv[2:]:
    dst, src = spec.split("=", 1)
    if src.startswith("@"): links[dst] = src[1:]; continue
    files[dst] = src
    if open(src, "rb").read(4) == b"\x7fELF":
        r = subprocess.run(["ldd", src], capture_output=True, text=True, env={"PATH": os.environ["PATH"]})
        for m in re.finditer(r"^\s+(?:(\S+) => )?(/\S+) \(0x", r.stdout, re.M):
            # A library from somewhere only this machine's loader cache knows goes where every loader looks.
            std = m[2].startswith(("/lib/", "/lib64/", "/usr/lib/", "/usr/lib64/")) or not m[1]
            files.setdefault(m[2] if std else "/lib/x86_64-linux-gnu/" + m[1], os.path.realpath(m[2]))
for d in list(files) + list(links):
    while d != "/": d = os.path.dirname(d); dirs.add(d)
ents = [(d, None, 0o40755, "") for d in sorted(dirs)] + [(p, None, 0o120777, t) for p, t in links.items()] + [(p, s, 0o100755, "") for p, s in sorted(files.items())]
page = lambda n: (n + 4095) & ~4095
names, table = b"", []
base = 64 + 64 * len(ents)
for p, s, m, t in ents:
    po = base + len(names); names += p.encode(); lo = base + len(names); names += t.encode()
    table.append([po, len(p.encode()), 0, os.path.getsize(s) if s else 0, m, lo, len(t.encode()), 0])
at = page(base + len(names))
for e in table:
    e[2] = at; at += page(e[3])
with open(out, "wb") as f:
    f.write(struct.pack("<8sQ48x", b"BLOODFS1", len(ents)))
    for e in table: f.write(struct.pack("<8Q", *e))
    f.write(names)
    for e, (p, s, m, t) in zip(table, ents):
        if s:
            f.seek(e[2]); 
            with open(s, "rb") as g:
                while (b := g.read(1 << 20)): f.write(b)
    f.truncate(at)
print(f"{out}: {len(files)} files, {at >> 20} MB")
