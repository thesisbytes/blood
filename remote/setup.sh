#!/usr/bin/env bash
# Sets up tabs on this machine for this user. Never uses sudo. Safe to run again. Undo: ./setup.sh --undo
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
B=$HOME/.local/bin; U=$HOME/.config/systemd/user
case "${SHELL:-}" in *zsh) RC=$HOME/.zshrc ;; *) RC=$HOME/.bashrc ;; esac
unhook() { [ -f "$RC" ] && sed -i --follow-symlinks '/^# >>> tabs >>>$/,/^# <<< tabs <<<$/d' "$RC" || true; }
if [ "${1:-}" = --undo ]; then
  unhook; systemctl --user disable tabs.service 2>/dev/null || true
  rm -f "$B/tabs" "$B/blood-vm" "$U/tabs.service"; echo "Removed. Kept ~/.config/tabs.conf and any running tmux session."; exit
fi
mkdir -p "$B" "$U" "$HOME/.config"
install -m 755 "$HERE/tabs" "$HERE/blood-vm" "$B/"
[ -e "$HOME/.config/tabs.conf" ] || cp "$HERE/tabs.conf" "$HOME/.config/tabs.conf"
[ -f "$RC" ] && [ ! -e "$RC.before-tabs" ] && cp "$RC" "$RC.before-tabs"
unhook
cat >> "$RC" <<'R'
# >>> tabs >>>
# SSH logins land in the tmux tabs. Detach (Ctrl-B D) for a plain shell, or connect with: ssh -t xps env NOTABS=1 bash
case ":$PATH:" in *":$HOME/.local/bin:"*) ;; *) PATH="$HOME/.local/bin:$PATH" ;; esac
if [ -n "${SSH_CONNECTION:-}" ] && [ -z "${TMUX:-}${NOTABS:-}" ] && [ -t 0 ] && [ -t 1 ]; then
  case $- in *i*) tabs || echo "tabs failed; here's a plain shell" ;; esac
fi
# <<< tabs <<<
R
cat > "$U/tabs.service" <<'R'
[Unit]
Description=tmux tabs from ~/.config/tabs.conf
[Service]
Type=oneshot
RemainAfterExit=yes
Environment=TERM=xterm-256color
ExecStart=%h/.local/bin/tabs --start
KillMode=none
[Install]
WantedBy=default.target
R
sed -i '/^KillMode=none$/d' "$U/tabs.service"
systemctl --user daemon-reload 2>/dev/null && systemctl --user enable tabs.service 2>/dev/null || echo "note: couldn't enable the boot service from this login"
echo "Done. Edit your tabs in ~/.config/tabs.conf"
for c in tmux claude codex qemu-system-x86_64; do "${SHELL:-bash}" -ic "command -v $c" >/dev/null 2>&1 || echo "missing: $c"; done
[ "$(loginctl show-user "$USER" -p Linger --value 2>/dev/null)" = yes ] || echo "To start tabs at boot, run: sudo loginctl enable-linger $USER"
[ ! -e /dev/kvm ] || [ -w /dev/kvm ] || echo "Optional, faster BloodOS (then log in again): sudo usermod -aG kvm $USER"
