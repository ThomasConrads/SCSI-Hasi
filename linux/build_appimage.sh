#!/bin/bash
set -e
make
rm -rf AppDir SCSI-Hasi-x86_64.AppImage
mkdir -p AppDir/usr/bin AppDir/usr/share/icons/hicolor/128x128/apps
cp scsi-hasi AppDir/usr/bin/scsi-hasi
cp scsi-hasi.png AppDir/scsi-hasi.png
cp scsi-hasi.png AppDir/usr/share/icons/hicolor/128x128/apps/scsi-hasi.png

cat << 'EOD' > AppDir/scsi-hasi.desktop
[Desktop Entry]
Name=SCSI-Hasi
Exec=AppRun
Icon=scsi-hasi
Type=Application
Categories=System;Utility;
EOD

cat << 'EOR' > AppDir/AppRun
#!/bin/bash
HERE="$(dirname "$(readlink -f "$0")")"
if [ "$EUID" -ne 0 ]; then
    xhost +si:localuser:root >/dev/null 2>&1 || true
    exec pkexec env DISPLAY="$DISPLAY" XAUTHORITY="$XAUTHORITY" GDK_BACKEND=x11 "$HERE/usr/bin/scsi-hasi" "$@"
fi
export GDK_BACKEND=x11
exec "$HERE/usr/bin/scsi-hasi" "$@"
EOR
chmod +x AppDir/AppRun

if [ ! -f appimagetool-x86_64.AppImage ]; then
    wget -q "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage"
    chmod +x appimagetool-x86_64.AppImage
fi
ARCH=x86_64 ./appimagetool-x86_64.AppImage --appimage-extract-and-run AppDir SCSI-Hasi-x86_64.AppImage
echo "Fertig: SCSI-Hasi-x86_64.AppImage"
