# 🐰 SCSI-Hasi for Linux (`SG_IO` SCSI Bus Manager)

Native Linux port of **SCSI-Hasi** supporting parallel SCSI HBAs (ATTO ExpressPCI UL4/UL5, Adaptec, LSI/Symbios), SAS controllers, and USB/FireWire-to-SCSI bridges via Linux **`SG_IO`** (`/dev/sgX` & `/sys/class/scsi_host`).

## ✨ Features
* **Direct `SG_IO` SCSI Pass-Through:** Sends raw CDBs (`INQUIRY 0x12`, `START STOP UNIT 0x1B`, `FORMAT UNIT 0x04` with rotating `[| / - \]` hardware progress spinner, `MODE SELECT 0x15` for `SWP` write-protect unlock).
* **Live Bus Rescan & Partitioning:** Triggers `/sys/class/scsi_host/host*/scan` and partitions drives with `parted`.
* **Multi-Filesystem Formatting:** Formats drives/partitions as **ext2**, **ext3**, **ext4**, **XFS**, **Btrfs**, **ReiserFS**, **HFS+** (`mkfs.hfsplus`), **FAT32** (`mkfs.vfat`), and **exFAT** (`mkfs.exfat`).
* **Low-Level Zero-Fill (`0x00`) & 1:1 Imaging:** Byte-accurate sector zero-fill (`0–100%` live progress), 1:1 raw image backup (`.img`), and restore (`.img` / `.hda` for **BlueSCSI / ZuluSCSI / RaSCSI**) plus sequential read speed benchmark (`MB/s`).
* **Bilingual UI (🇩🇪 / 🇬🇧) & Easter Egg:** Instant German/English toggle and the classic Monty Python tribute in the *About* dialog.

## 🚀 Quick Start (Python `SG_IO` GUI)
```bash
sudo apt install python3-tk parted e2fsprogs dosfstools exfatprogs hfsprogs xfsprogs btrfs-progs
sudo python3 scsi_hasi_linux.py
```

## 🛠️ Native C / GTK3 Build & AppImage
* **1-Click Installer:** `sudo ./install.sh`
* **Standalone AppImage:** `./build_appimage.sh`

> **Note on Eject / Spin-Down (`CDB 0x1B`):** Unmount active partitions before spinning down a drive, otherwise the Linux kernel or desktop automounter (`udisks2`) may wake the disk up again on subsequent I/O.

## ⚠️ Disclaimer
**USE AT YOUR OWN RISK:** Low-level format (`0x00` / `0x04`), partitioning, and raw imaging overwrite data permanently. Always verify the selected `/dev/sdX` / `/dev/sgX` target first.
