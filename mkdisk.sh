#!/bin/sh
# Builds disk.img, the Linux programs BloodOS can run, from what this machine has:
# the test programs in programs/, busybox, bash, git, and Claude Code (yours if installed, else fetched with npm).
# CLAUDE_BIN=/path/to/claude picks a specific Claude binary.
set -eu
cd "$(dirname "$0")"
W=build/disk; mkdir -p $W
set --
for p in hello threads hostile files flood events fetch rawkeys signals procs procs2 keeps ptys serve; do
  if cc -O2 -static programs/$p.c -o $W/$p -lpthread -lm 2>/dev/null || cc -O2 programs/$p.c -o $W/$p -lpthread -lm; then set -- "$@" /bin/$p=$W/$p; fi
done
BB=$(command -v busybox || true)
if [ -n "$BB" ]; then
  set -- "$@" /bin/busybox="$BB"
  for a in sh ls stty cat uname date sleep head tail wc grep find env id pwd vi echo mkdir rm cp mv touch true false sed sort tr which \
           seq basename dirname cut tee xargs awk diff du printf expr test yes more less nl od hexdump md5sum sha256sum tar gzip gunzip \
           uniq rev tac stat ln chmod readlink realpath mktemp dd hostname whoami nproc rmdir cmp fold paste split tty; do set -- "$@" /bin/$a=@busybox; done
else
  echo "no busybox here (sudo apt install busybox-static), skipping it"
fi
is_elf() { [ -f "$1" ] && [ "$(head -c 4 "$1" | tail -c 3)" = ELF ]; }
# A real shell and git, which Claude's Bash tool needs, and tmux, which needs virtual terminals.
# Scripts on PATH with these names don't count.
for t in bash git tmux; do
  for c in /bin/$t /usr/bin/$t "$(command -v $t || true)"; do
    if [ -n "$c" ] && c=$(readlink -f "$c") && is_elf "$c"; then set -- "$@" /bin/$t="$c"; break; fi
  done
done
CL=${CLAUDE_BIN:-}
for c in "$(command -v claude || true)" "$HOME/.local/bin/claude"; do
  [ -z "$CL" ] && [ -n "$c" ] && c=$(readlink -f "$c") && is_elf "$c" && CL=$c
done
if [ -z "$CL" ] && command -v npm >/dev/null; then
  echo "fetching Claude Code with npm..."
  (cd $W && rm -rf package && npm pack @anthropic-ai/claude-code-linux-x64 >/dev/null 2>&1 && tar xzf anthropic-ai-claude-code-linux-x64-*.tgz) && CL=$W/package/claude
fi
# git's templates for a new repository, so `git init` has nothing to warn about.
if [ -d /usr/share/git-core/templates ]; then
  for f in $(find /usr/share/git-core/templates -type f ! -name '* *'); do set -- "$@" "$f=$f"; done
fi
# What full-screen programs need to know about terminals: the entries for the usual TERM names.
for n in xterm xterm-256color screen screen-256color tmux tmux-256color linux vt100 ansi dumb; do
  for d in /usr/share/terminfo /lib/terminfo /etc/terminfo; do
    f=$d/$(printf %.1s "$n")/$n
    if [ -f "$f" ]; then set -- "$@" "/usr/share/terminfo/$(printf %.1s "$n")/$n=$(readlink -f "$f")"; break; fi
  done
done
# The UTF-8 locale that LANG=C.UTF-8 names. tmux refuses to start without one.
if [ -d /usr/lib/locale/C.utf8 ]; then
  for f in $(find /usr/lib/locale/C.utf8 -type f); do set -- "$@" "$f=$f"; done
fi
# The certificate authorities this machine trusts, in case a program wants them for TLS.
[ -f /etc/ssl/certs/ca-certificates.crt ] && set -- "$@" /etc/ssl/certs/ca-certificates.crt=/etc/ssl/certs/ca-certificates.crt
if [ -n "$CL" ] && is_elf "$CL"; then set -- "$@" /bin/claude="$CL"; else echo "no Claude Code binary found, skipping it"; fi
./mkimage.py disk.img "$@"
