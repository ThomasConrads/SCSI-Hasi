# 🐰 SCSI-Hasi for Windows XP – Windows 11 (`IOCTL_SCSI_PASS_THROUGH_DIRECT`)

Native Win32 C port of **SCSI-Hasi** (`_WIN32_WINNT=0x0501`) with zero external runtimes (no Python or .NET needed) — runs from **Windows XP (x86)** up to **Windows 11 (x64)**.

## ✨ Features
* **Full SCSI Bus Topology (ID 0–15 + Host Initiator ID 7):** Automatically detects SCSI HBAs (ATTO ExpressPCI UL4/UL5, Adaptec, LSI/Symbios) & USB/SAS bridges, locks internal SATA/AHCI/NVMe & `C:\` drives, and displays partitions with `●`/`○` mount status.
* **Direct SCSI Pass-Through (`SPTD`):** Sends raw CDBs (`START STOP UNIT 0x1B` for HDD spin-down / SyQuest & Zip eject, `FORMAT UNIT 0x04` low-level format, `MODE SELECT 0x15` for `SWP=0` write-protect unlock).
* **SCSI S.M.A.R.T. & G-List Diagnostics:** Double-click any drive to inspect Sense/ASC health, Temperature (`0x0D`), Start/Stop Cycles (`0x0E`), Power-On Time (`0x15`/`0x55`), and Grown Defects (`0x37`).
* **Low-Level Format (`0x00` / `0x04`), Rescue Backup & Restore:** Cancellable sector zero-fill (`0x00`), 1:1 & forward/reverse **Rescue** raw imaging (`.img`), `.img`/`.hda` restore, sequential read speed test (`MB/s` + `MiB/s`), and system-tray background mode.

## 🚀 Build Standalone `SCSI-Hasi.exe`
Double-click **`build_win.bat`** (supports **MinGW-w64 `gcc`** or **MSVC `cl`** targeting Subsystem `5.01` for Windows XP through Windows 11). Run **`SCSI-Hasi.exe`** as **Administrator**.

> **Hinweis zu Eject / Spin-Down (`CDB 0x1B`):** Damit Windows eine Festplatte nach einem Spin-Down nicht automatisch über aktive Dateisystem-Handles wieder hochfährt, sollten gemountete Partitionen bei Mehrfach-Partitionierung vorher über **Unmount** abgemeldet werden (bei frisch mit `0x00` / `0x04` formatierten oder ungemounteten Laufwerken greift Spin-Down direkt).
