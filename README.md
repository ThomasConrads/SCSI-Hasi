# 🐰 SCSI-Hasi — Universal SCSI Bus Manager (macOS · Windows · Linux)

<img src="screenshots/SCSI-Hasi.png" width="128" align="right" alt="SCSI-Hasi Icon">

**SCSI-Hasi** is a native Universal SCSI Bus Manager (`x86_64` + `arm64`) inspired by classic Mac OS tools like *SCSIProbe* and *FWB Hard Disk ToolKit*. It brings live SCSI bus probing, hardware bus resets, volume mounting, SyQuest/Zip/Jaz ejection, HDD spin-down, partitioning, formatting with FWB-style desktop volume icons, low-level zero-filling (`0x00`), raw SCSI CDB pass-through (`FORMAT UNIT 0x04`, `MODE SELECT 0x15`), 1:1 raw imaging (`Backup .img` & `Restore .img/.hda` for BlueSCSI/ZuluSCSI), and read benchmarking to modern macOS (Sonoma / Sequoia / Tahoe & older Intel/Apple Silicon Macs), Windows, and Linux.

*(Deutsche Beschreibung weiter unten / German description below)*  
*"Hasi" is a German term of endearment for a cute little bunny, often used for loved ones — plus it makes a catchy rhyme with "SCSI" (pronounced "scuzzy")!*

## 📸 Screenshot
![SCSI-Hasi Main & About Window](screenshots/SCSI-Hasi.jpg)

---

## ✨ Features (English)
* **Universal Bus Discovery:** Detects parallel SCSI HBAs (`IOSCSIParallelInterfaceController` — ATTO ExpressPCI UL4/UL5, Adaptec, LSI/Symbios) as well as SAS, FireWire-SBP2, and USB-to-SCSI bridges (`IOSCSIPeripheralDeviceNub`).
* **ATTO UL4/UL5 Hot-Plug Rescan & Reset:** Cleanly unmounts active volumes and uses native IOKit probe bitmasks (`0xFF7F0001` / `0xFF7F0002`) to scan and reset SCSI targets without rebooting.
* **Expandable Partition Tree & Inspector:** Displays whole disks (`diskX`) alongside all child partitions (`diskXsY`), volume names, mount status, and sizes — double-click any device to inspect SCSI Inquiry details and hardware write-protect status.
* **Mount, Unmount & SyQuest/HDD Eject / Spin-Down:** Sends `diskutil eject` plus native SCSI `START STOP UNIT` (`CDB 0x1B`) to eject SyQuest/Zip/Jaz cartridges (`LoEj=1`) or spin down enterprise hard drives (`Start=0`).
* **Partition & Format (with FWB Desktop Volume Icon Picker):** Supports **Apple Partition Map (APM)**, **GUID (GPT)**, and **MBR** with **HFS+**, **JHFS+**, **APFS**, **FAT32**, **ExFAT**, and optional Linux filesystems (`ext2/3/4`, `reiserfs`, `xfs`, `btrfs` via Homebrew `mkfs.*`). Choose an FWB-style desktop icon (SCSI-Hasi Bunny, Classic SCSI HDD, SyQuest/Zip cartridge, CD-ROM/MO, Standard macOS, or custom `.icns`/image) right inside the dialog.
* **Low-Level Format (`0x00` & `0x04`) + Universal Raw SCSI Pass-Through:** Byte-accurate sector zero-fill (`0–100%` live progress), hardware SCSI `FORMAT UNIT` (`CDB 0x04` with rotating `[| / - \]` spinner), and `MODE SELECT` (`CDB 0x15`) to clear software write-protect (`SWP`) bits via a one-click Codeless Kext in *Preferences (`⌘,`)*.
* **1:1 Raw Backup (`.img`), Restore (`.img` / `.hda`) & Speed Benchmark:** Creates and restores bit-exact raw disk images (ideal for **BlueSCSI / ZuluSCSI / RaSCSI** SD-card images) with live `0–100%` progress and measures sequential read throughput in `MB/s` with automatic SCSI bus speed classification.
* **Dock or Color Menu Bar Mode + Bilingual UI (🇩🇪 / 🇬🇧):** Switch live between standalone Dock app and full-color macOS Menu Bar resident mode (`Preferences…` `⌘,`), with optional Launch at Login.

### 💡 Tip for Classic HFS & Freshly Zeroed Media on Modern macOS
* **Freshly Zeroed (`0x00`) Drives:** After a full zero-fill, macOS will display *"The disk you attached was not readable by this computer"* — simply click **Ignore** and format/partition the drive in SCSI-Hasi.
* **Classic Mac OS Standard (HFS) Media:** macOS Catalina (10.15) and newer removed kernel-level read support for classic **HFS** volumes. Install **macFUSE** together with **`hfsfuse`** (or use `hfsutils` / SheepShaver / QEMU) to mount and browse classic HFS disks directly in Finder.

---

## ✨ Funktionen (Deutsch)
* **Universelle SCSI- & SAS-Erkennung:** Unterstützt parallele SCSI-Controller (ATTO UL4/UL5, Adaptec, LSI/Symbios) sowie SAS-, FireWire- und USB-to-SCSI-Adapter.
* **ATTO UL4/UL5 Hot-Plug-Scan & Reset:** Meldet gemountete Volumes sauber ab, scannt und resettet SCSI-Busse im laufenden Betrieb ohne Neustart.
* **Aufklappbarer Partitionsbaum & Detail-Inspektor:** Zeigt Laufwerke (`diskX`) inklusive aller Partitionen (`diskXsY`), Volumennamen, Mount-Status und Schreibschutz-Status per Doppelklick.
* **Mount, Unmount & Eject / Spin-Down:** Wirft SyQuest/Zip/Jaz-Wechselmedien motorisiert aus (`SCSI START STOP UNIT 0x1B, LoEj=1`) und fährt Festplatten-Spindeln leise herunter (`Start=0`).
* **Partitionieren & Formatieren (inkl. FWB-Desktop-Icon-Auswahl):** Unterstützt **Apple Partition Map (APM)**, **GUID (GPT)** und **MBR** mit **HFS+**, **JHFS+**, **APFS**, **FAT32**, **ExFAT** sowie Linux-Dateisystemen (`ext2/3/4`, `reiserfs`, `xfs`, `btrfs` über Homebrew). Wähle direkt im Dialog ein FWB-Desktop-Icon (SCSI-Hasi Bunny, Classic-SCSI-HDD, SyQuest/Zip-Cartridge, CD-ROM/MO, Standard-macOS oder eigenes `.icns`/Bild).
* **Low-Level-Format (`0x00` & `0x04`) + Raw SCSI Pass-Through:** Byte-genaues Nullen (`0–100 %` Live-Fortschritt), hardwareseitiges `SCSI FORMAT UNIT (0x04)` mit drehendem `[| / - \]`-Spinner und `MODE SELECT (0x15)` zum Löschen von `SWP`-Schreibschutz-Bits (über 1-Klick-Codeless-Kext in den *Einstellungen `⌘,`*).
* **1:1-Image-Backup (`.img`), Restore (`.img` / `.hda`) & Speed-Test (`MB/s`):** Bitgenaue Raw-Images für **BlueSCSI / ZuluSCSI / RaSCSI** und Emulatoren mit Live-`0–100 %`-Anzeige sowie Geschwindigkeitsmessung inkl. SCSI-Bus-Klasse.
* **Dock- oder farbiger Menüleisten-Modus + DE/EN-Umschalter:** Umschaltbar unter *Einstellungen (`⌘,`)* inklusive Autostart bei Anmeldung.

---

## 📦 Ready-to-Run Downloads (Releases)
Don't want to compile from source? Grab the pre-built binaries directly from the [**Releases**](../../releases) page:
* **macOS (Universal Intel & Apple Silicon):** `SCSI-Hasi-macOS-Universal.zip`
  * *Gatekeeper Note:* Because this free open-source build is not notarized with a paid Apple Developer ID, macOS may show *"App is damaged / unidentified developer"* on first launch. Simply run once in Terminal:
    ```bash
    xattr -cr /Applications/SCSI-Hasi.app
    ```
    or right-click `SCSI-Hasi.app` → **Open**.
* **Windows (XP x86 & Win 7/10/11 x64):** `SCSI-Hasi-Windows.zip` & `windows/scsi_hasi_win.py`
* **Linux (x86_64 GTK3 / Python + SG_IO):** `linux/scsi_hasi_linux.py`, 1-Click Installer (`linux/install.sh`) & AppImage Builder (`linux/build_appimage.sh`) — see [`linux/README.md`](linux/README.md)

---

## 🛠️ Build & Installation (macOS)

### Requirements / Voraussetzungen
* **macOS:** 10.13 High Sierra up to macOS Sonoma / Sequoia / Tahoe (Universal Binary: **Intel `x86_64` & Apple Silicon `arm64`**)
* **Build Tools:** Xcode (Command Line Tools / macOS SDK)
* **SCSI Hardware:** Any macOS-supported parallel SCSI HBA (e.g. ATTO ExpressPCI UL4/UL5, Adaptec, LSI), SAS controller, FireWire-SBP2, or USB-to-SCSI adapter.

### Building from Source / Selbst kompilieren
1. Open `macos/SCSI-Hasi/SCSI-Hasi.xcodeproj` in **Xcode**.
2. Select the target **SCSI-Hasi**:
   * Under **General → Frameworks, Libraries, and Embedded Content**, ensure `IOKit.framework` and `DiskArbitration.framework` are linked.
   * Under **Signing & Capabilities**, remove **App Sandbox** so IOKit probing and `diskutil` / raw device access can operate unrestricted.
3. Choose **Product → Build For → Profiling** (Release build) or press **⌘R** to run directly.
4. Copy `SCSI-Hasi.app` from `Products/Release/` into `/Applications`.

---

## 🌐 Cross-Platform Implementations
Because SCSI Command Descriptor Blocks (CDBs like `INQUIRY`, `START STOP UNIT`, `FORMAT UNIT`, `MODE SELECT`) are standardized across operating systems, all three ports share the same UI layout, bilingual interface, live byte-progress bars, `[| / - \]` hardware format spinner, BlueSCSI `.hda` support, and Monty Python Easter egg:
* **`/macos`** — Native Cocoa / Objective-C / IOKit (`SCSI-Hasi.app`, Universal `x86_64` + `arm64`)
* **`/windows`** — Native Win32 C (`IOCTL_SCSI_PASS_THROUGH_DIRECT`) & Python GUI (`windows/scsi_hasi_win.py`)
* **`/linux`** — Native C / GTK3 & Python GUI (`linux/scsi_hasi_linux.py` via `SG_IO` on `/dev/sgX` & `/sys/class/scsi_host`)

---

## ⚠️ Disclaimer / Haftungsausschluss
**USE AT YOUR OWN RISK / NUTZUNG AUF EIGENES RISIKO:**  
SCSI-Hasi performs low-level storage operations including partitioning, formatting, zero-filling, and raw SCSI CDB pass-through commands (`FORMAT UNIT`, `MODE SELECT`, `START STOP UNIT`). Always verify the selected target device and back up important data before executing write or format operations. The authors accept **no liability** for any data loss, hardware damage, or unintended modifications resulting from the use of this software.

---

## 📜 License / Lizenz
Copyright © 2026 **Tom Conrads & Gemini**  
Licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [`LICENSE.txt`](LICENSE.txt) for details.
