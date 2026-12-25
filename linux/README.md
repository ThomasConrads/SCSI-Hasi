# 🐰 SCSI-Hasi for Linux (GTK3 + SG_IO)

### Quick Build & Run (openSUSE / Debian / Ubuntu / Fedora)

    # 1. Install build dependencies:
    sudo zypper install -y git gcc gtk3-devel parted
    # Debian/Ubuntu: sudo apt install -y git build-essential libgtk-3-dev parted

    # 2. Clone, compile & launch:
    git clone https://github.com/ThomasConrads/SCSI-Hasi.git
    cd SCSI-Hasi/linux
    make
    sudo ./scsi-hasi

*(Optional: Run `sudo make install` to add SCSI-Hasi with its icon to your application menu.)*
