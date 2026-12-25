# 🐰 SCSI-Hasi for Windows (`IOCTL_SCSI_PASS_THROUGH_DIRECT`)

Native Windows port of **SCSI-Hasi** supporting parallel SCSI HBAs (ATTO ExpressPCI UL4/UL5, Adaptec, LSI/Symbios), SAS controllers, and USB/FireWire-to-SCSI bridges via Win32 **`IOCTL_SCSI_PASS_THROUGH_DIRECT`** (`\\.\PhysicalDriveX`, `\\.\CdRomX`, `\\.\ScsiX:`).

## ✨ Features
* **Direct SCSI Pass-Through (`SPTD`):** Sends raw CDBs (`INQUIRY 0x12`, `START STOP UNIT 0x1B` for HDD spin-down / SyQuest & Zip eject, `FORMAT UNIT 0x04` with rotating `[| / - \]` hardware progress spinner, `MODE SELECT 0x15` for `SWP` write-protect unlock).
* **Live Bus Rescan & Partitioning:** Triggers `IOCTL_SCSI_RESCAN_BUS` and partitions/formats drives via `diskpart` (MBR + exFAT/NTFS).
* **Low-Level Zero-Fill (`0x00`) & 1:1 Imaging:** Byte-accurate sector zero-fill (`0–100%` live progress), 1:1 raw image backup (`.img`), and restore (`.img` / `.hda` for **BlueSCSI / ZuluSCSI / RaSCSI**) plus sequential read speed benchmark (`MB/s`).
* **Bilingual UI (🇩🇪 / 🇬🇧) & Easter Egg:** Instant German/English toggle and the classic Monty Python tribute in the *About* dialog.

## 🚀 Quick Start (Python Win32 GUI)
Run an **Administrator** Command Prompt / PowerShell:
```bat
python scsi_hasi_win.py
```

## 🛠️ Native Win32 C Build (Windows XP x86 & Win 7/10/11 x64)
Compile `scsi_hasi_win.c` with MinGW-w64 or Visual Studio (`cl.exe` / `gcc -mwindows scsi_hasi_win.c -o SCSI-Hasi.exe -lcomctl32 -lwinmm`).

## ⚠️ Disclaimer
**USE AT YOUR OWN RISK:** Low-level format (`0x00` / `0x04`), partitioning, and raw imaging overwrite data permanently. Always verify the selected `PhysicalDriveX` target first.
