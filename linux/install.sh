#!/usr/bin/env bash
set -e
if [ "$(id -u)" -ne 0 ]; then
  echo "Bitte mit sudo ausführen: sudo ./install.sh"
  exit 1
fi
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
if command -v apt-get >/dev/null 2>&1; then
  apt-get update -qq
  apt-get install -y -qq python3-tk parted dosfstools e2fsprogs pkexec x11-xserver-utils >/dev/null
fi
mkdir -p /opt/scsi-hasi /usr/local/bin /usr/share/icons/hicolor/128x128/apps /usr/share/applications
cp -f "$SCRIPT_DIR/scsi_hasi_linux.py" /opt/scsi-hasi/scsi_hasi_linux.py
chmod 755 /opt/scsi-hasi/scsi_hasi_linux.py
if [ -f "$SCRIPT_DIR/scsi-hasi.png" ]; then
  cp -f "$SCRIPT_DIR/scsi-hasi.png" /opt/scsi-hasi/scsi-hasi.png
  cp -f "$SCRIPT_DIR/scsi-hasi.png" /usr/share/icons/hicolor/128x128/apps/scsi-hasi.png
fi
cat << 'WRAP' > /usr/local/bin/scsi-hasi
#!/usr/bin/env bash
xhost +SI:localuser:root >/dev/null 2>&1 || true
exec pkexec env DISPLAY="${DISPLAY:-:0}" XAUTHORITY="${XAUTHORITY:-$HOME/.Xauthority}" python3 /opt/scsi-hasi/scsi_hasi_linux.py "$@"
WRAP
chmod 755 /usr/local/bin/scsi-hasi
cp -f "$SCRIPT_DIR/scsi-hasi.desktop" /usr/share/applications/scsi-hasi.desktop
chmod 644 /usr/share/applications/scsi-hasi.desktop
gtk-update-icon-cache -f /usr/share/icons/hicolor >/dev/null 2>&1 || true
update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
echo "✅ SCSI-Hasi erfolgreich installiert!"
