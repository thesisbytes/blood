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
           uniq rev tac stat ln chmod readlink realpath mktemp dd hostname whoami nproc rmdir cmp fold paste split tty sync ps pidof pgrep \
           timeout df kill killall free top uptime watch time base64 bc cal clear egrep fgrep expand unexpand truncate unlink strings shuf \
           sha1sum sha512sum xxd unzip bzip2 bunzip2 bzcat xz unxz xzcat zcat chown chgrp getopt groups logname factor dos2unix unix2dos usleep \
           setsid nc wget renice w who patch cpio ed dc crc32 link ts su setpriv; do
    # Only what this machine's busybox really has.
    if "$BB" --list | grep -qx "$a"; then set -- "$@" /bin/$a=@busybox; fi
  done
  # Nearly every script npm or pip installs starts with "#!/usr/bin/env node" or the like.
  set -- "$@" /usr/bin/env=@/bin/busybox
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
# What gets used every day besides Claude: git over https, Python, and ssh going out.
# git's helper for http and https (one program under two names; a wrapper script does not count).
if is_elf /usr/lib/git-core/git-remote-http; then
  set -- "$@" /usr/lib/git-core/git-remote-http=/usr/lib/git-core/git-remote-http /usr/lib/git-core/git-remote-https=/usr/lib/git-core/git-remote-http
fi
if is_elf "$(readlink -f "$(command -v ssh || echo /nonexistent)")"; then set -- "$@" /bin/ssh="$(readlink -f "$(command -v ssh)")" /usr/bin/ssh="$(readlink -f "$(command -v ssh)")"; fi   # scp looks for /usr/bin/ssh
# node and npm, when this machine has them: the program, and npm's own files from beside it.
NODE=$(readlink -f "$(command -v node || echo /nonexistent)")
if is_elf "$NODE"; then
  set -- "$@" /bin/node="$NODE" /usr/bin/node=@/bin/node
  NPM=$(dirname "$(dirname "$NODE")")/lib/node_modules/npm
  if [ -f "$NPM/lib/cli.js" ]; then
    for f in $(find "$NPM" -type f ! -name '* *' ! -path '*/man/*' ! -path '*/docs/*'); do set -- "$@" "/usr/lib/node_modules/npm${f#$NPM}=$f"; done
    printf '%s\n' '#!/bin/node' "require('/usr/lib/node_modules/npm/lib/cli.js')(process)" > $W/npm
    printf '%s\n' '#!/bin/node' "require('/usr/lib/node_modules/npm/bin/npx-cli.js')" > $W/npx
    set -- "$@" /bin/npm=$W/npm /bin/npx=$W/npx
  fi
fi
# `services` and `service NAME stop|start|restart` from a shell, for root: they ask the kernel through /proc/services
# and say what the prompt's own would.
printf '%s\n' '#!/bin/bash' 'exec cat /proc/services' > $W/services
printf '%s\n' '#!/bin/bash' 'if [ $# -ne 2 ]; then echo "usage: service NAME stop, start or restart"; exit 2; fi' \
  'exec 3<>/proc/services || { echo "service: only root may do this"; exit 1; }' 'echo "$1 $2" >&3 || exit 1' 'exec cat <&3' > $W/service
set -- "$@" /bin/services=$W/services /bin/service=$W/service
# `adduser NAME [GROUP]`, `deluser NAME [GROUP]`, `addgroup NAME` and `delgroup NAME` from a shell, for root: the kernel
# does it, as at its own prompt (docs/users.md).
for u in adduser:+user:2 deluser:-user:2 addgroup:+group:1 delgroup:-group:1; do
  cmd=${u%%:*}; rest=${u#*:}; word=${rest%%:*}; most=${rest##*:}
  printf '%s\n' '#!/bin/bash' "if [ \$# -lt 1 ] || [ \$# -gt $most ]; then echo \"usage: $cmd NAME$([ $most = 2 ] && echo ' [GROUP]')\"; exit 2; fi" \
    "exec 3<>/proc/services || { echo \"$cmd: only root may do this\"; exit 1; }" "echo \"$word \$*\" >&3 || exit 1" 'exec cat <&3' > $W/$cmd
  set -- "$@" /bin/$cmd=$W/$cmd
done
# Python: the system's interpreter and its standard library, without tests, caches and the graphical parts.
PY=$(readlink -f /usr/bin/python3 2>/dev/null || true)
if is_elf "$PY"; then
  LIB=$("$PY" -c 'import sysconfig; print(sysconfig.get_path("stdlib"))' 2>/dev/null || true)
  if [ -d "$LIB" ]; then
    set -- "$@" /bin/python3="$PY" "$PY=$PY"
    [ "$PY" = /usr/bin/python3 ] || set -- "$@" /usr/bin/python3=@/bin/python3
    for f in $(find "$LIB" -type f ! -name '* *' ! -path '*/test/*' ! -path '*/tests/*' ! -path '*/__pycache__/*' ! -path '*/idlelib/*' \
               ! -path '*/tkinter/*' ! -path '*/turtledemo/*' ! -path '*/lib2to3/*' ! -path '*/config-*' \
               ! -path '*/dist-packages/*' ! -path '*/site-packages/*'); do set -- "$@" "$f=$f"; done
    # Debian and Ubuntu keep the pip that ensurepip installs here, not inside ensurepip.
    for f in /usr/share/python-wheels/pip-*.whl; do [ -f "$f" ] && set -- "$@" "$f=$f"; done
  fi
fi
# An SSH server: OpenSSH's own sshd and ssh-keygen, a configuration that takes keys only, and a script that
# starts it. No key of any kind is put on this disk: the host key is made on first start (and kept by the keep
# drive), and the public key that may sign in is named by whoever starts the machine (see remote/blood-vm).
if is_elf /usr/sbin/sshd && is_elf "$(readlink -f "$(command -v ssh-keygen || echo /nonexistent)")"; then
  set -- "$@" /usr/sbin/sshd=/usr/sbin/sshd /bin/ssh-keygen="$(readlink -f "$(command -v ssh-keygen)")"
  cat > $W/sshd_config <<'EOF'
Port 22
HostKey /etc/ssh/ssh_host_ed25519_key
AuthorizedKeysFile .ssh/authorized_keys
PermitRootLogin prohibit-password
PasswordAuthentication no
KbdInteractiveAuthentication no
UsePAM no
UseDNS no
PidFile none
StrictModes yes
Subsystem sftp /usr/lib/openssh/sftp-server
EOF
  cat > $W/start-sshd <<'EOF'
#!/bin/bash
# Starts the SSH server. Who may sign in is the one public key the machine was started with:
#   BLOODOS_SSH_KEY=~/.ssh/id_ed25519.pub BLOODOS_FORWARD=2222:22 remote/blood-vm
# then, from that machine: ssh -p 2222 root@127.0.0.1
key=$(sed -n 's/.*sshkey=\(\(ssh-ed25519\|ssh-rsa\|ecdsa-sha2-nistp[0-9]*\) [A-Za-z0-9+\/=]*\).*/\1/p' /proc/cmdline)
if [ -z "$key" ]; then echo "start-sshd: no public key was given when the machine was started, so nobody could sign in. Not starting."; exit 1; fi
if ! grep -q eth0 /proc/net/dev; then echo "start-sshd: this machine has no network card, so there is nothing to listen on. Not starting."; exit 1; fi
# Already listening? Then there is nothing to start (a second sshd would find the port taken and give up).
if (exec 3<>/dev/tcp/127.0.0.1/22) 2>/dev/null; then echo "start-sshd: already running."; exit 0; fi
mkdir -p /run/sshd /root/.ssh && chmod 755 /run/sshd && chmod 700 /root/.ssh || exit 1
echo "$key" > /root/.ssh/authorized_keys && chmod 600 /root/.ssh/authorized_keys || exit 1
if [ ! -f /etc/ssh/ssh_host_ed25519_key ]; then
  ssh-keygen -q -t ed25519 -N '' -f /etc/ssh/ssh_host_ed25519_key || exit 1
  echo "start-sshd: made this machine's host key."
fi
chmod 600 /etc/ssh/ssh_host_ed25519_key
/usr/sbin/sshd -f /etc/ssh/sshd_config || exit 1
# sshd goes to the background before it listens: say so only once the port answers.
for i in 1 2 3 4 5 6 7 8 9 10; do
  if (exec 3<>/dev/tcp/127.0.0.1/22) 2>/dev/null; then echo "start-sshd: listening on port 22, keys only."; exit 0; fi
  sleep 1
done
echo "start-sshd: sshd did not come up."; exit 1
EOF
  # It is the first of the programs that start by themselves (docs/services.md): once, before the first prompt. Without
  # a public key it says so in /var/log/sshd.log and ends.
  printf '%s\n' 'run /bin/start-sshd' 'again no' > $W/sshd.service
  set -- "$@" /etc/ssh/sshd_config=$W/sshd_config /bin/start-sshd=$W/start-sshd /etc/services/sshd=$W/sshd.service
  # For copying files over SSH: sftp's server side, and scp.
  if is_elf /usr/lib/openssh/sftp-server; then set -- "$@" /usr/lib/openssh/sftp-server=/usr/lib/openssh/sftp-server; fi
  if is_elf "$(readlink -f "$(command -v scp || echo /nonexistent)")"; then set -- "$@" /bin/scp="$(readlink -f "$(command -v scp)")"; fi
fi
# The certificate authorities this machine trusts, in case a program wants them for TLS.
[ -f /etc/ssl/certs/ca-certificates.crt ] && set -- "$@" /etc/ssl/certs/ca-certificates.crt=/etc/ssl/certs/ca-certificates.crt
# OpenSSL (Python, ssh's helpers) looks for the same list under these names.
[ -f /etc/ssl/certs/ca-certificates.crt ] && set -- "$@" /etc/ssl/cert.pem=/etc/ssl/certs/ca-certificates.crt /usr/lib/ssl/cert.pem=/etc/ssl/certs/ca-certificates.crt
if [ -n "$CL" ] && is_elf "$CL"; then set -- "$@" /bin/claude="$CL"; else echo "no Claude Code binary found, skipping it"; fi
./mkimage.py disk.img "$@"
