#!/bin/sh
# Builds disk.img, the Linux programs BloodOS can run, from what this machine has:
# the two test programs in programs/, busybox, and Claude Code (yours if installed, else fetched with npm).
# CLAUDE_BIN=/path/to/claude picks a specific Claude binary.
set -eu
cd "$(dirname "$0")"
W=build/disk; mkdir -p $W
set --
for p in hello threads hostile files flood events fetch rawkeys signals; do
  if cc -O2 -static programs/$p.c -o $W/$p -lpthread -lm 2>/dev/null || cc -O2 programs/$p.c -o $W/$p -lpthread -lm; then set -- "$@" /bin/$p=$W/$p; fi
done
BB=$(command -v busybox || true)
if [ -n "$BB" ]; then
  set -- "$@" /bin/busybox="$BB"
  for a in sh ls cat uname date sleep head wc grep find env id pwd vi; do set -- "$@" /bin/$a=@busybox; done
else
  echo "no busybox here (sudo apt install busybox-static), skipping it"
fi
is_elf() { [ -f "$1" ] && [ "$(head -c 4 "$1" | tail -c 3)" = ELF ]; }
CL=${CLAUDE_BIN:-}
for c in "$(command -v claude || true)" "$HOME/.local/bin/claude"; do
  [ -z "$CL" ] && [ -n "$c" ] && c=$(readlink -f "$c") && is_elf "$c" && CL=$c
done
if [ -z "$CL" ] && command -v npm >/dev/null; then
  echo "fetching Claude Code with npm..."
  (cd $W && rm -rf package && npm pack @anthropic-ai/claude-code-linux-x64 >/dev/null 2>&1 && tar xzf anthropic-ai-claude-code-linux-x64-*.tgz) && CL=$W/package/claude
fi
# The certificate authorities this machine trusts, in case a program wants them for TLS.
[ -f /etc/ssl/certs/ca-certificates.crt ] && set -- "$@" /etc/ssl/certs/ca-certificates.crt=/etc/ssl/certs/ca-certificates.crt
if [ -n "$CL" ] && is_elf "$CL"; then set -- "$@" /bin/claude="$CL"; else echo "no Claude Code binary found, skipping it"; fi
./mkimage.py disk.img "$@"
