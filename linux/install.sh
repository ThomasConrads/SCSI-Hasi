#!/bin/bash
set -e
echo "=== Installing SCSI-Hasi for Linux (GTK3 + SG_IO + Wayland/X11 Polkit) ==="

if command -v apt-get >/dev/null 2>&1; then
    apt-get update
    apt-get install -y build-essential libgtk-3-dev parted x11-xserver-utils
elif command -v zypper >/dev/null 2>&1; then
    zypper install -y gcc gtk3-devel parted xhost
elif command -v dnf >/dev/null 2>&1; then
    dnf install -y gcc gtk3-devel parted xorg-x11-server-utils
fi

make
make install
update-desktop-database /usr/share/applications 2>/dev/null || true
echo "Done! You can now launch SCSI-Hasi directly from your application menu / dock."
