# 🐰 SCSI-Hasi — Universal SCSI Bus Manager for macOS

<img src="screenshots/SCSI-Hasi.png" width="128" align="right" alt="SCSI-Hasi Icon">

**SCSI-Hasi** is a native Universal macOS utility (`x86_64` + `arm64`) inspired by classic Mac OS tools like *SCSIProbe* and *FWB Hard Disk ToolKit*. It brings live SCSI bus probing, hardware bus resets, volume mounting, SyQuest/Zip/Jaz ejection, HDD spin-down, partitioning, formatting, low-level zero-filling, raw SCSI CDB pass-through (`FORMAT UNIT`, `MODE SELECT`), 1:1 raw imaging, and read benchmarking to modern macOS (Sonoma / Sequoia / Tahoe & older Intel/Apple Silicon Macs).

*(Deutsche Beschreibung weiter unten / German description below)*  
*"Hasi" is a German term of endearment for a cute little bunny, often used for loved ones — plus it makes a catchy rhyme with "SCSI" (pronounced "scuzzy")!*

## 📸 Screenshot
![SCSI-Hasi Main & About Window](screenshots/SCSI-Hasi.jpg)

---

## ✨ Features (English)
* **Universal Bus Discovery:** Detects parallel SCSI HBAs (`IOSCSIParallelInterfaceController` — ATTO ExpressPCI UL4/UL5, Adaptec, LSI/Symbios) as well as SAS, FireWire-SBP2, and USB-to-SCSI bridges (`IOSCSIPeripheralDeviceNub`).
* **ATTO UL4/UL5 Hot-Plug Rescan & Reset:** Cleanly unmounts active volumes and uses native IOKit probe bitmasks (`0xFF7F0001` / `0xFF7F0002`) to scan and reset SCSI targets without rebooting.
* **Expandable Partition Tree & Inspector:** Displays whole disks (`diskX`) alongside all child partitions (`diskXsY`), volume names, mount status, and sizes — double-click any device to inspect SCSI Inquiry details and hardware write-protect status.
* **Mount, Unmount & SyQuest/HDD Eject / Spin-Down:** Sends `diskutil eject` plus native SCSI `START STOP UNIT` (`CDB 0x1B`, `LoEj=1, Start=0`) to eject SyQuest/Zip/Jaz cartridges or spin down noisy enterprise drives.
* **Partition & Format (with Custom Desktop Volume Icon):** Supports **Apple Partition Map (APM)**, **GUID (GPT)**, and **MBR** with **HFS+**, **JHFS+**, **APFS**, **FAT32**, **ExFAT**, and optional Linux filesystems (`ext2/3/4`, `reiserfs`, `xfs`, `btrfs` via Homebrew `mkfs.*`). Newly formatted volumes automatically receive the SCSI-Hasi desktop icon.
* **Low-Level Format (`0x00`) & Universal Raw SCSI Pass-Through:** Full sector zero-fill (`diskutil zeroDisk`), hardware SCSI `FORMAT UNIT` (`CDB 0x04`), and `MODE SELECT` (`CDB 0x15`) to clear software write-protect (`SWP`) bits via an optional one-click Codeless Kext in *Preferences (`⌘,`)*.
* **1:1 Raw Backup (`.img`) & Speed Benchmark:** Creates bit-exact raw disk images via `/dev/rdiskX` and measures sequential read throughput in `MB/s` with automatic SCSI bus speed classification.
* **Dock or Menu Bar Mode + Bilingual UI (🇩🇪 / 🇬🇧):** Switch live between standalone Dock app and macOS Menu Bar resident mode (`Preferences…` `⌘,`), with optional Launch at Login.

### 💡 Tip for Classic Mac OS Standard (HFS) Media on Modern macOS
macOS Catalina (10.15) and newer removed kernel-level read support for classic **Mac OS Standard (HFS)** volumes. Do **not** click *Initialize* when macOS warns that a classic disk is unreadable — install **macFUSE** together with **`hfsfuse`** (or use `hfsutils` / SheepShaver / QEMU) to mount and browse classic HFS disks directly in Finder.

---

## ✨ Funktionen (Deutsch)
* **Universelle SCSI- & SAS-Erkennung:** Unterstützt parallele SCSI-Controller (ATTO UL4/UL5, Adaptec, LSI/Symbios) sowie SAS-, FireWire- und USB-to-SCSI-Adapter.
* **ATTO UL4/UL5 Hot-Plug-Scan & Reset:** Meldet gemountete Volumes sauber ab, scannt und resettet SCSI-Busse im laufenden Betrieb ohne Neustart.
* **Aufklappbarer Partitionsbaum & Detail-Inspektor:** Zeigt Laufwerke (`diskX`) inklusive aller Partitionen (`diskXsY`), Volumennamen, Mount-Status und Schreibschutz-Status per Doppelklick.
* **Mount, Unmount & Eject / Spin-Down:** Wirft SyQuest/Zip/Jaz-Wechselmedien motorisiert aus (`SCSI START STOP UNIT 0x1B`) und fährt Festplatten-Spindeln leise herunter.
* **Partitionieren & Formatieren (inkl. Volume-Icon):** Unterstützt **Apple Partition Map (APM)**, **GUID (GPT)** und **MBR** mit **HFS+**, **JHFS+**, **APFS**, **FAT32**, **ExFAT** sowie Linux-Dateisystemen (`ext2/3/4`, `reiserfs`, `xfs`, `btrfs` über Homebrew).
* **Low-Level-Format (`0x00`) & Raw SCSI Pass-Through:** Sektorgenaues Nullen, hardwareseitiges `SCSI FORMAT UNIT (0x04)` und `MODE SELECT (0x15)` zum Löschen von `SWP`-Schreibschutz-Bits (über optionales 1-Klick-Codeless-Kext in den *Einstellungen `⌘,`*).
* **1:1-Image-Backup (`.img`) & Speed-Test (`MB/s`):** Bitgenaue Raw-Images für Emulatoren und Geschwindigkeitsmessung inkl. SCSI-Bus-Klasse.
* **Dock- oder Menüleisten-Modus + DE/EN-Umschalter:** Umschaltbar unter *Einstellungen (`⌘,`)* inklusive Autostart bei Anmeldung.

---

## 📦 Ready-to-Run Downloads (Releases)
Don't want to compile from source? Grab the pre-built binaries directly from the [**Releases**](../../releases) page:
* **macOS (Universal Intel & Apple Silicon):** `SCSI-Hasi-macOS-Universal.zip`
  * *Gatekeeper Note:* Because this free open-source build is not notarized with a paid Apple Developer ID, macOS may show *"App is damaged / unidentified developer"* on first launch. Simply run once in Terminal:
    ```bash
    xattr -cr /Applications/SCSI-Hasi.app
    ```
    or right-click `SCSI-Hasi.app` → **Open**.
* **Windows (XP x86 & Win 7/10/11 x64):** SCSI-Hasi-Windows.zip
* **Linux (x86_64):** `SCSI-Hasi-Linux-x86_64` *(Coming soon)*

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

## 🗺️ Roadmap: Cross-Platform Ports
Because SCSI Command Descriptor Blocks (CDBs like `INQUIRY`, `START STOP UNIT`, `FORMAT UNIT`, `MODE SELECT`) are standardized across operating systems, native ports sharing the same UI layout, icons, bilingual interface, and Monty Python Easter egg are planned in this repository:
* **`/macos`** — Native Cocoa / Objective-C / IOKit *(Available now)*
* **/windows** — Native Win32 C (IOCTL_SCSI_PASS_THROUGH_DIRECT, zero external dependencies) *(Available now)*
* **`/linux`** — Native C / GTK3 (`SG_IO` on `/dev/sgX` * **`/linux`** — Native C / GTK3 (`SG_IO` on `/dev/sgX` & `/sys/class/scsi_host`, tested on openSUSE) *(Planned)* `/sys/class/scsi_host`, tested on Debian 13 * **`/linux`** — Native C / GTK3 (`SG_IO` on `/dev/sgX` & `/sys/class/scsi_host`, tested on openSUSE) *(Planned)* openSUSE) *(1-Click Installer available now)*


## ⚠️ Disclaimer / Haftungsausschluss
**USE AT YOUR OWN RISK / NUTZUNG AUF EIGENES RISIKO:**  
SCSI-Hasi performs low-level storage operations including partitioning, formatting, zero-filling, and raw SCSI CDB pass-through commands (`FORMAT UNIT`, `MODE SELECT`, `START STOP UNIT`). Always verify the selected target device and back up important data before executing write or format operations. The authors accept **no liability** for any data loss, hardware damage, or unintended modifications resulting from the use of this software.


## 📜 License / Lizenz
Copyright © 2026 **Tom Conrads & Gemini**  
Licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [`LICENSE.txt`](LICENSE.txt) for details.
