#!/usr/bin/env bash
# One-line install on the Steam Frame (Desktop Mode, Konsole):
#   curl -fsSL https://raw.githubusercontent.com/HresTonoseZ/software-vr-frame-awake/main/packaging/get.sh | bash
# Downloads the package of the newest GitHub release and runs its installer.
set -euo pipefail
REPO="HresTonoseZ/software-vr-frame-awake"
NAME="frameawake"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
echo "Downloading the newest $NAME release..."
curl -fsSL "https://github.com/$REPO/releases/latest/download/$NAME-aarch64.tar.gz" -o "$tmp/pkg.tar.gz"
tar -xzf "$tmp/pkg.tar.gz" -C "$tmp"
bash "$tmp/$NAME/install.sh"
