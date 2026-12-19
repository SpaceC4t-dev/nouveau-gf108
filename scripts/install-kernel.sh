#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK_DIR="${WORK_DIR:-$ROOT_DIR/work}"
mkdir -p "$WORK_DIR"

if [ ! -d "$WORK_DIR/nouveau-dkms" ]; then
  git clone --depth 1 https://github.com/Twilight0/nouveau-dkms.git "$WORK_DIR/nouveau-dkms"
fi
if [ ! -d "$WORK_DIR/nouveau-utils" ]; then
  git clone --depth 1 https://github.com/Twilight0/nouveau-utils.git "$WORK_DIR/nouveau-utils"
fi

echo "Installing nouveau-dkms..."
(cd "$WORK_DIR/nouveau-dkms" && sudo make install)

echo "Installing openSUSE modprobe.d overrides..."
sudo install -Dm644 "$ROOT_DIR/configs/modprobe.d/nouveau.conf" /etc/modprobe.d/nouveau.conf
sudo install -Dm644 "$ROOT_DIR/configs/modprobe.d/09-nvidia-modprobe-bbswitch-G04.conf" /etc/modprobe.d/09-nvidia-modprobe-bbswitch-G04.conf
sudo install -Dm644 "$ROOT_DIR/configs/modprobe.d/nvidia-default.conf" /etc/modprobe.d/nvidia-default.conf

DKMS_VER=$(awk -F'"' '/^PACKAGE_VERSION=/{print $2}' "$WORK_DIR/nouveau-dkms/dkms.conf" 2>/dev/null || echo "3.1.1")
if ! /usr/sbin/dkms status "nouveau-dkms/${DKMS_VER}" 2>/dev/null | grep -q "nouveau-dkms"; then
  sudo /usr/sbin/dkms add -m nouveau-dkms -v "$DKMS_VER" || true
fi
sudo /usr/sbin/dkms install -m nouveau-dkms -v "$DKMS_VER" -k "$(uname -r)" --force

echo "Installing nouveau-utils and enabling nouveau-dynclockd..."
(cd "$WORK_DIR/nouveau-utils" && sudo make install)
sudo systemctl daemon-reload
sudo systemctl enable --now nouveau-dynclockd.service

echo "Done. Reboot or reload nouveau to apply."
