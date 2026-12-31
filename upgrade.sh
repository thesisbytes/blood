#!/bin/sh
# Move BloodOS to a newer Blood: ./upgrade.sh [X.Y.Z]   (default: newest release)
# Installs it, rebuilds, boots the result in QEMU, and changes BLOOD_VERSION only if every test passes.
set -eu
cd "$(dirname "$0")"
OLD=$(cat BLOOD_VERSION)
NEW=${1:-$(git ls-remote --tags --refs https://github.com/anomalyco/blood 'v*' | sed 's|.*/v||' | grep -E '^[0-9]+\.[0-9]+\.[0-9]+$' | sort -V | tail -1)}
echo "Blood $OLD -> $NEW"
[ "$NEW" != "$OLD" ] || { echo "already current"; exit 0; }
if [ ! -x "$HOME/.blood/toolchains/v$NEW/blood" ]; then
  T=$(mktemp -d); curl -fsSL "https://raw.githubusercontent.com/anomalyco/blood/v$NEW/tools/install/install.sh" -o "$T/install.sh"
  sh "$T/install.sh" --version "$NEW" --no-default
fi
if ./build.sh "$NEW" && ./test.py; then
  echo "$NEW" > BLOOD_VERSION; echo "UPGRADED to Blood $NEW. New image: build/bloodos.iso"
else
  echo "Blood $NEW broke BloodOS. Staying on $OLD (its migration notes: 'blood guide upgrading')."; ./build.sh "$OLD"; exit 1
fi
