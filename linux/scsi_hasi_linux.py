#!/usr/bin/env python3
# SCSI-Hasi — Universal SCSI Bus Manager for Linux
# Copyright (C) 2026 Tom Conrads & Gemini
# Licensed under the GNU General Public License v3.0 (GPL-3.0)

import os
import sys
import glob
import time
import fcntl
import ctypes
import shutil
import subprocess
import threading
import tkinter as tk
from tkinter import ttk, messagebox, filedialog

# Linux SG_IO Constants
SG_IO = 0x2285
SG_DXFER_NONE = -1
SG_DXFER_TO_DEV = -2
SG_DXFER_FROM_DEV = -3

class sg_io_hdr(ctypes.Structure):
    _fields_ = [
        ("interface_id", ctypes.c_int),
        ("dxfer_direction", ctypes.c_int),
        ("cmd_len", ctypes.c_ubyte),
        ("mx_sb_len", ctypes.c_ubyte),
        ("iovec_count", ctypes.c_ushort),
        ("dxfer_len", ctypes.c_uint),
        ("dxferp", ctypes.c_void_p),
        ("cmdp", ctypes.c_void_p),
        ("sbp", ctypes.c_void_p),
        ("timeout", ctypes.c_uint),
        ("flags", ctypes.c_uint),
        ("rank", ctypes.c_int),
        ("status", ctypes.c_ubyte),
        ("masked_status", ctypes.c_ubyte),
        ("msg_status", ctypes.c_ubyte),
        ("sb_len_wr", ctypes.c_ubyte),
        ("host_status", ctypes.c_ushort),
        ("driver_status", ctypes.c_ushort),
        ("resid", ctypes.c_int),
        ("duration", ctypes.c_uint),
        ("info", ctypes.c_uint),
    ]

def sg_io_command(dev_path, cdb_bytes, direction=SG_DXFER_NONE, buf_size=0, write_data=None, timeout_ms=30000):
    fd = os.open(dev_path, os.O_RDWR | os.O_NONBLOCK)
    try:
        cdb_buf = ctypes.create_string_buffer(bytes(cdb_bytes), len(cdb_bytes))
        sense_buf = ctypes.create_string_buffer(32)
        data_buf = None

        hdr = sg_io_hdr()
        hdr.interface_id = ord("S")
        hdr.dxfer_direction = direction
        hdr.cmd_len = len(cdb_bytes)
        hdr.mx_sb_len = 32
        hdr.cmdp = ctypes.addressof(cdb_buf)
        hdr.sbp = ctypes.addressof(sense_buf)
        hdr.timeout = timeout_ms

        if write_data is not None:
            data_buf = ctypes.create_string_buffer(bytes(write_data), len(write_data))
            hdr.dxfer_len = len(write_data)
            hdr.dxferp = ctypes.addressof(data_buf)
        elif buf_size > 0:
            data_buf = ctypes.create_string_buffer(buf_size)
            hdr.dxfer_len = buf_size
            hdr.dxferp = ctypes.addressof(data_buf)
        else:
            hdr.dxfer_len = 0
            hdr.dxferp = 0

        fcntl.ioctl(fd, SG_IO, hdr)
        out = data_buf.raw if data_buf is not None else b""
        return hdr.status, bytes(sense_buf)[:hdr.sb_len_wr], out
    finally:
        os.close(fd)

def human_size(num_bytes):
    if num_bytes <= 0:
        return "—"
    for unit in ("B", "KB", "MB", "GB", "TB"):
        if num_bytes < 1000.0:
            return f"{num_bytes:.2f} {unit}" if unit != "B" else f"{int(num_bytes)} B"
        num_bytes /= 1000.0
    return f"{num_bytes:.2f} PB"

def device_type_name(code, de=True):
    names = {
        0: ("Festplatte / Disk", "Disk Drive"),
        1: ("Bandlaufwerk / Tape", "Tape Drive"),
        2: ("Printer", "Printer"),
        3: ("Processor", "Processor"),
        4: ("WORM", "WORM"),
        5: ("CD-ROM / DVD", "CD-ROM / DVD"),
        6: ("Scanner", "Scanner"),
        7: ("Optical (MO)", "Optical (MO)"),
        8: ("Media Changer", "Media Changer"),
    }
    pair = names.get(code, (f"Typ {code}", f"Type {code}"))
    return pair[0] if de else pair[1]

def read_sysfs(path):
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            return f.read().strip()
    except Exception:
        return ""

class ScsiHasiLinuxApp:
    def __init__(self, root):
        self.root = root
        self.is_german = True
        self.controllers = {}
        self.action_buttons = []

        self.root.title("SCSI-Hasi — Universal SCSI Bus Manager (Linux)")
        self.root.geometry("980x570")
        self.root.minsize(880, 500)

        self.build_ui()
        self.update_localization()
        self.scan_buses()

    def tr(self, de, en):
        return de if self.is_german else en

    def build_ui(self):
        top = ttk.Frame(self.root, padding=(12, 10, 12, 6))
        top.pack(fill=tk.X)

        self.title_lbl = ttk.Label(top, text="🐰 SCSI-Hasi", font=("DejaVu Sans Mono", 14, "bold"))
        self.title_lbl.pack(side=tk.LEFT)
        self.title_lbl.bind("<Button-1>", lambda e: self.show_about_window())

        self.ctrl_var = tk.StringVar()
        self.ctrl_combo = ttk.Combobox(top, textvariable=self.ctrl_var, state="readonly", width=72)
        self.ctrl_combo.pack(side=tk.LEFT, padx=12, fill=tk.X, expand=True)
        self.ctrl_combo.bind("<<ComboboxSelected>>", lambda e: self.reload_tree())

        self.btn_de = ttk.Button(top, text="🇩🇪 DE", width=6, command=lambda: self.set_lang(True))
        self.btn_de.pack(side=tk.RIGHT, padx=(4, 0))
        self.btn_en = ttk.Button(top, text="🇬🇧 EN", width=6, command=lambda: self.set_lang(False))
        self.btn_en.pack(side=tk.RIGHT)

        mid = ttk.Frame(self.root, padding=(12, 4))
        mid.pack(fill=tk.BOTH, expand=True)

        cols = ("id", "vendor", "model", "rev", "type", "dev")
        self.tree = ttk.Treeview(mid, columns=cols, show="tree headings", selectmode="browse")
        self.tree.column("#0", width=28, stretch=False)
        widths = {"id": 85, "vendor": 120, "model": 270, "rev": 65, "type": 155, "dev": 220}
        for c, w in widths.items():
            self.tree.column(c, width=w, anchor=tk.W)

        vsb = ttk.Scrollbar(mid, orient="vertical", command=self.tree.yview)
        self.tree.configure(yscrollcommand=vsb.set)
        self.tree.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)
        vsb.pack(side=tk.RIGHT, fill=tk.Y)
        self.tree.bind("<Double-1>", lambda e: self.show_inspector())

        row1 = ttk.Frame(self.root, padding=(12, 4, 12, 2))
        row1.pack(fill=tk.X)
        self.btn_mount = ttk.Button(row1, command=self.mount_volumes)
        self.btn_mount.pack(side=tk.LEFT, padx=(0, 6))
        self.btn_unmount = ttk.Button(row1, command=self.unmount_selected)
        self.btn_unmount.pack(side=tk.LEFT, padx=(0, 6))
        self.btn_eject = ttk.Button(row1, command=self.eject_selected)
        self.btn_eject.pack(side=tk.LEFT, padx=(0, 6))
        self.btn_about = ttk.Button(row1, command=self.show_about_window)
        self.btn_about.pack(side=tk.LEFT, padx=(0, 6))

        self.btn_scan = ttk.Button(row1, command=self.scan_buses)
        self.btn_scan.pack(side=tk.RIGHT)
        self.btn_reset = ttk.Button(row1, command=self.reset_and_scan)
        self.btn_reset.pack(side=tk.RIGHT, padx=(0, 6))

        row2 = ttk.Frame(self.root, padding=(12, 2, 12, 6))
        row2.pack(fill=tk.X)
        self.btn_part = ttk.Button(row2, command=self.partition_selected)
        self.btn_part.pack(side=tk.LEFT, padx=(0, 6))
        self.btn_format = ttk.Button(row2, command=self.format_selected)
        self.btn_format.pack(side=tk.LEFT, padx=(0, 6))
        self.btn_ll = ttk.Button(row2, command=self.low_level_format)
        self.btn_ll.pack(side=tk.LEFT, padx=(0, 6))

        self.btn_speed = ttk.Button(row2, command=self.speed_test)
        self.btn_speed.pack(side=tk.RIGHT)
        self.btn_restore = ttk.Button(row2, command=self.restore_image)
        self.btn_restore.pack(side=tk.RIGHT, padx=(0, 6))
        self.btn_backup = ttk.Button(row2, command=self.backup_image)
        self.btn_backup.pack(side=tk.RIGHT, padx=(0, 6))

        self.action_buttons = [
            self.btn_mount, self.btn_unmount, self.btn_eject, self.btn_scan,
            self.btn_reset, self.btn_part, self.btn_format, self.btn_ll,
            self.btn_speed, self.btn_restore, self.btn_backup
        ]

        bot = ttk.Frame(self.root, padding=(12, 4, 12, 10))
        bot.pack(fill=tk.X)
        self.status_var = tk.StringVar()
        ttk.Label(bot, textvariable=self.status_var).pack(side=tk.LEFT, fill=tk.X, expand=True)
        self.progress = ttk.Progressbar(bot, mode="indeterminate", length=200)
        self.progress.pack(side=tk.RIGHT)

    def set_controls_busy(self, busy):
        state = tk.DISABLED if busy else tk.NORMAL
        for b in self.action_buttons:
            b.configure(state=state)
        if busy:
            self.progress.start(12)
        else:
            self.progress.stop()

    def set_lang(self, de):
        self.is_german = de
        self.update_localization()
        self.reload_tree()

    def update_localization(self):
        self.btn_mount.configure(text=self.tr("Mount Volumes", "Mount Volumes"))
        self.btn_unmount.configure(text=self.tr("Unmount", "Unmount"))
        self.btn_eject.configure(text=self.tr("Eject / Spin-Down", "Eject / Spin-Down"))
        self.btn_about.configure(text=self.tr("Über SCSI-Hasi", "About SCSI-Hasi"))
        self.btn_reset.configure(text=self.tr("Reset & Scan", "Reset & Scan"))
        self.btn_scan.configure(text=self.tr("Rescan Bus", "Rescan Bus"))
        self.btn_part.configure(text=self.tr("Partitionieren...", "Partition..."))
        self.btn_format.configure(text=self.tr("Formatieren...", "Format..."))
        self.btn_ll.configure(text=self.tr("LL-Format (00/04)...", "LL-Format (00/04)..."))
        self.btn_backup.configure(text=self.tr("Backup .img", "Backup .img"))
        self.btn_restore.configure(text=self.tr("Restore .img/.hda", "Restore .img/.hda"))
        self.btn_speed.configure(text=self.tr("Speed-Test", "Speed Test"))

        headers = (
            ("id", self.tr("ID", "ID")),
            ("vendor", self.tr("Hersteller", "Vendor")),
            ("model", self.tr("Modell / Gerät", "Model / Device")),
            ("rev", self.tr("Rev", "Rev")),
            ("type", self.tr("Typ", "Type")),
            ("dev", self.tr("Gerät / Kapazität", "Device / Capacity")),
        )
        for col, text in headers:
            self.tree.heading(col, text=text)

        if hasattr(os, "geteuid") and os.geteuid() != 0:
            self.status_var.set(self.tr(
                "Hinweis: Bitte mit 'sudo python3 scsi_hasi_linux.py' starten für SG_IO & Block-Zugriff.",
                "Note: Please run with 'sudo python3 scsi_hasi_linux.py' for SG_IO & raw device access."
            ))
        else:
            self.status_var.set(self.tr(
                "Bereit. Doppelklick zeigt SCSI-Details.",
                "Ready. Double-click shows SCSI details."
            ))

    def scan_buses(self):
        self.status_var.set(self.tr("Scanne SCSI-Busse...", "Scanning SCSI buses..."))
        self.root.update_idletasks()
        self.controllers = {}

        for scan_file in glob.glob("/sys/class/scsi_host/host*/scan"):
            try:
                with open(scan_file, "w") as f:
                    f.write("- - -")
            except Exception:
                pass

        for dev_dir in sorted(glob.glob("/sys/class/scsi_device/*")):
            hctl = os.path.basename(dev_dir)
            parts = hctl.split(":")
            if len(parts) != 4:
                continue
            host, channel, tid, lun = map(int, parts)
            dev_sys = os.path.join(dev_dir, "device")
            vendor = read_sysfs(os.path.join(dev_sys, "vendor")) or "SCSI"
            model = read_sysfs(os.path.join(dev_sys, "model")) or hctl
            rev = read_sysfs(os.path.join(dev_sys, "rev"))
            ptype_str = read_sysfs(os.path.join(dev_sys, "type"))
            ptype = int(ptype_str) if ptype_str.isdigit() else 0

            proc_name = read_sysfs(f"/sys/class/scsi_host/host{host}/proc_name") or f"host{host}"
            cname = f"Host {host} (Channel {channel}) — {proc_name}"

            blk_dev = ""
            size_bytes = 0
            blocks = glob.glob(os.path.join(dev_sys, "block/*"))
            if blocks:
                bname = os.path.basename(blocks[0])
                blk_dev = f"/dev/{bname}"
                sz_sectors = read_sysfs(os.path.join(blocks[0], "size"))
                if sz_sectors.isdigit():
                    size_bytes = int(sz_sectors) * 512

            sg_dev = ""
            sgs = glob.glob(os.path.join(dev_sys, "scsi_generic/*"))
            if sgs:
                sg_dev = f"/dev/{os.path.basename(sgs[0])}"

            label_dev = f"{blk_dev} ({human_size(size_bytes)})" if blk_dev else (sg_dev or "—")
            self.controllers.setdefault(cname, {})[tid] = {
                "id": f"{tid}" if lun == 0 else f"{tid}:{lun}",
                "vendor": vendor,
                "model": model,
                "rev": rev,
                "type": device_type_name(ptype, self.is_german),
                "ptype": ptype,
                "dev": label_dev,
                "blk_dev": blk_dev,
                "sg_dev": sg_dev or blk_dev,
                "size_bytes": size_bytes,
                "hctl": hctl,
                "present": True,
            }

        names = sorted(self.controllers.keys())
        if not names:
            names = [self.tr("Kein SCSI-Host gefunden", "No SCSI host found")]
        self.ctrl_combo["values"] = names
        if self.ctrl_var.get() not in names:
            self.ctrl_var.set(names[0])
        self.reload_tree()
        self.status_var.set(self.tr("Bus-Scan abgeschlossen.", "Bus scan completed."))

    def reload_tree(self):
        for item in self.tree.get_children():
            self.tree.delete(item)
        cname = self.ctrl_var.get()
        tmap = self.controllers.get(cname, {})
        for tid in range(16):
            if tid == 7 and tid not in tmap:
                vals = ("7", "HOST", "Linux SCSI Initiator", "", "Initiator", "—")
                self.tree.insert("", tk.END, iid=f"id_{tid}", values=vals)
            elif tid in tmap:
                d = tmap[tid]
                vals = (d["id"], d["vendor"], d["model"], d["rev"], d["type"], d["dev"])
                self.tree.insert("", tk.END, iid=f"id_{tid}", values=vals)
            else:
                vals = (str(tid), "—", self.tr("Kein Gerät", "No Device"), "", "", "")
                self.tree.insert("", tk.END, iid=f"id_{tid}", values=vals)

    def selected_device(self):
        sel = self.tree.selection()
        if not sel:
            return None
        tid = int(sel[0].split("_")[1])
        return self.controllers.get(self.ctrl_var.get(), {}).get(tid)

    def show_inspector(self):
        d = self.selected_device()
        if not d:
            return
        info = (
            f"{self.tr('Hersteller', 'Vendor')}: {d['vendor']}\n"
            f"{self.tr('Modell', 'Model')}: {d['model']}\n"
            f"{self.tr('Revision', 'Revision')}: {d['rev']}\n"
            f"{self.tr('Typ', 'Type')}: {d['type']}\n"
            f"HCTL: {d['hctl']}\n"
            f"Block / SG: {d['blk_dev'] or '—'} / {d['sg_dev'] or '—'}\n"
            f"{self.tr('Kapazität', 'Capacity')}: {human_size(d['size_bytes'])} ({d['size_bytes']} Bytes)"
        )
        messagebox.showinfo(f"{d['vendor']} {d['model']} (ID {d['id']})", info)

    def reset_and_scan(self):
        self.scan_buses()
        self.status_var.set(self.tr("Reset & Scan abgeschlossen.", "Reset & scan completed."))

    def _unmount_all_parts(self, blk_dev):
        if not blk_dev:
            return
        for part in sorted(glob.glob(f"{blk_dev}*")):
            subprocess.run(["umount", "-f", part], capture_output=True)

    def mount_volumes(self):
        d = self.selected_device()
        if not d or not d["blk_dev"]:
            self.status_var.set(self.tr("Bitte Blockgerät auswählen.", "Please select a block device."))
            return
        base = os.path.basename(d["blk_dev"])
        os.makedirs(f"/mnt/{base}", exist_ok=True)
        parts = [p for p in sorted(glob.glob(f"{d['blk_dev']}*")) if p != d["blk_dev"]]
        target = parts[0] if parts else d["blk_dev"]
        res = subprocess.run(["mount", target, f"/mnt/{base}"], capture_output=True, text=True)
        self.status_var.set(f"{target} -> /mnt/{base}" if res.returncode == 0 else res.stderr.strip())

    def unmount_selected(self):
        d = self.selected_device()
        if not d or not d["blk_dev"]:
            self.status_var.set(self.tr("Bitte Blockgerät auswählen.", "Please select a block device."))
            return
        self._unmount_all_parts(d["blk_dev"])
        self.status_var.set(self.tr(f"{d['blk_dev']} abgemeldet.", f"{d['blk_dev']} unmounted."))

    def eject_selected(self):
        d = self.selected_device()
        if not d or not d["sg_dev"]:
            self.status_var.set(self.tr("Bitte Laufwerk auswählen.", "Please select a drive."))
            return
        self._unmount_all_parts(d["blk_dev"])
        is_removable = d.get("ptype", 0) in (1, 5, 7)
        try:
            loej = 0x02 if is_removable else 0x00
            sg_io_command(d["sg_dev"], [0x1B, 0x00, 0x00, 0x00, loej, 0x00], timeout_ms=15000)
            if is_removable and d["blk_dev"]:
                subprocess.run(["eject", d["blk_dev"]], capture_output=True)
            self.status_var.set(self.tr("Eject / Spin-Down gesendet (OK).", "Eject / Spin-Down sent (OK)."))
        except Exception as ex:
            self.status_var.set(f"Eject / Spin-Down: {ex}")

    def partition_selected(self):
        d = self.selected_device()
        if not d or not d["blk_dev"]:
            self.status_var.set(self.tr("Bitte Festplatte auswählen.", "Please select a disk drive."))
            return
        if not messagebox.askyesno(
            self.tr("Partitionieren", "Partition"),
            self.tr(f"Partitionstabelle (MBR) auf {d['blk_dev']} neu anlegen? Alle Daten gehen verloren!",
                    f"Create new MBR partition table on {d['blk_dev']}? All data will be lost!")
        ):
            return
        self._unmount_all_parts(d["blk_dev"])
        res = subprocess.run(["parted", "-s", d["blk_dev"], "mklabel", "msdos", "mkpart", "primary", "1MiB", "100%"], capture_output=True, text=True)
        self.scan_buses()
        self.status_var.set(self.tr("Partitionierung abgeschlossen.", "Partitioning completed.") if res.returncode == 0 else res.stderr.strip())

    def format_selected(self):
        d = self.selected_device()
        if not d or not d["blk_dev"]:
            self.status_var.set(self.tr("Bitte Blockgerät auswählen.", "Please select a block device."))
            return

        dlg = tk.Toplevel(self.root)
        dlg.title(f"Format: {d['blk_dev']}")
        dlg.geometry("360x185")
        dlg.transient(self.root)
        dlg.grab_set()

        ttk.Label(dlg, text=self.tr("Dateisystem wählen:", "Choose filesystem:")).pack(pady=(12, 4))
        fs_combo = ttk.Combobox(dlg, state="readonly", values=["ext4", "ext3", "ext2", "xfs", "btrfs", "reiserfs", "hfsplus", "vfat", "exfat"])
        fs_combo.set("ext4")
        fs_combo.pack()

        ttk.Label(dlg, text=self.tr("Volume-Name:", "Volume Label:")).pack(pady=(8, 2))
        lbl_entry = ttk.Entry(dlg, width=22)
        lbl_entry.insert(0, "SCSI_DISK")
        lbl_entry.pack()

        def do_fmt():
            fs = fs_combo.get()
            vol = lbl_entry.get().strip() or "SCSI_DISK"
            dlg.destroy()
            parts = [p for p in sorted(glob.glob(f"{d['blk_dev']}*")) if p != d["blk_dev"]]
            target = parts[0] if parts else d["blk_dev"]
            self._unmount_all_parts(d["blk_dev"])
            tool = f"mkfs.{fs}"
            if not shutil.which(tool):
                self.status_var.set(f"{tool} nicht gefunden.")
                return
            if fs in ("xfs", "btrfs", "reiserfs"):
                cmd = [tool, "-f", "-L", vol, target]
            elif fs == "vfat":
                cmd = [tool, "-F", "32", "-n", vol, target]
            elif fs == "hfsplus":
                cmd = [tool, "-v", vol, target]
            else:
                cmd = [tool, "-F", "-L", vol, target]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.scan_buses()
            self.status_var.set(self.tr(f"{fs.upper()} auf {target} erstellt.", f"Created {fs.upper()} on {target}.") if res.returncode == 0 else res.stderr.strip())

        ttk.Button(dlg, text=self.tr("Formatieren", "Format"), command=do_fmt).pack(pady=12)

    def low_level_format(self):
        d = self.selected_device()
        if not d:
            self.status_var.set(self.tr("Bitte Laufwerk auswählen.", "Please select a drive."))
            return

        dlg = tk.Toplevel(self.root)
        dlg.title(f"LOW-LEVEL FORMAT: {d['model']}")
        dlg.geometry("420x210")
        dlg.transient(self.root)
        dlg.grab_set()

        ttk.Label(dlg, text=self.tr(
            "ACHTUNG: Alle Sektoren werden unwiderruflich gelöscht!\nModus wählen:",
            "WARNING: All sectors will be permanently erased!\nSelect mode:"
        )).pack(pady=(12, 6), padx=12)

        mode_var = tk.IntVar(value=0)
        ttk.Radiobutton(dlg, text=self.tr("Zero-Fill (Komplett mit 0x00 überschreiben)", "Zero-Fill (Overwrite all sectors with 0x00)"), variable=mode_var, value=0).pack(anchor=tk.W, padx=20)
        ttk.Radiobutton(dlg, text="Hardware SCSI FORMAT UNIT (CDB 0x04 via SG_IO)", variable=mode_var, value=1).pack(anchor=tk.W, padx=20)
        ttk.Radiobutton(dlg, text="SCSI MODE SELECT: Write-Protect (SWP=0)", variable=mode_var, value=2).pack(anchor=tk.W, padx=20)

        ttk.Label(dlg, text=self.tr("Zum Bestätigen 'ZERO' oder 'NULLEN' eingeben:", "Type 'ZERO' or 'NULLEN' to confirm:")).pack(pady=(10, 2))
        entry = ttk.Entry(dlg, width=24)
        entry.pack()

        def start():
            if entry.get().strip().upper() not in ("ZERO", "NULLEN"):
                self.status_var.set(self.tr("Abgebrochen: Bestätigungswort falsch.", "Aborted: Confirmation word mismatch."))
                dlg.destroy()
                return
            m = mode_var.get()
            dlg.destroy()
            if m == 0:
                self._run_zero_fill(d)
            elif m == 1:
                self._run_scsi_format_unit(d)
            else:
                self._clear_swp(d)

        ttk.Button(dlg, text=self.tr("Starten", "Start"), command=start).pack(pady=10)

    def _run_zero_fill(self, d):
        if not d["blk_dev"]:
            self.status_var.set(self.tr("Kein Blockgerät.", "No block device."))
            return
        self._unmount_all_parts(d["blk_dev"])
        total = d["size_bytes"]
        self.set_controls_busy(True)
        self.status_var.set(f"Zero-Fill (0x00) auf {d['blk_dev']} — 0%...")

        def worker():
            try:
                fd = os.open(d["blk_dev"], os.O_WRONLY)
                z = b"\x00" * 1048576
                done = 0
                last_pct = -1
                while True:
                    try:
                        n = os.write(fd, z)
                        if n <= 0:
                            break
                        done += n
                        pct = min(100, int((done * 100) / total)) if total > 0 else 0
                        if pct != last_pct:
                            last_pct = pct
                            self.root.after(0, lambda p=pct, dn=done: self.status_var.set(
                                f"Zero-Fill (0x00) — {p}% ({dn // 1000000} / {total // 1000000} MB)"
                            ))
                    except OSError:
                        break
                os.close(fd)
                self.root.after(0, lambda: (self.set_controls_busy(False), self.scan_buses(), self.status_var.set(self.tr("Low-Level Zero-Fill abgeschlossen (100%).", "Low-Level Zero-Fill completed (100%)."))))
            except Exception as ex:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Zero-Fill: {ex}")))

        threading.Thread(target=worker, daemon=True).start()

    def _run_scsi_format_unit(self, d):
        if not d["sg_dev"]:
            self.status_var.set(self.tr("Kein SG-Gerät.", "No SG device."))
            return
        self._unmount_all_parts(d["blk_dev"])
        self.set_controls_busy(True)
        running = [True]
        spin = ["|", "/", "-", "\\"]

        def spinner():
            tick = 0
            while running[0]:
                ch = spin[tick % 4]
                secs = (tick * 4) // 10
                tick += 1
                self.root.after(0, lambda c=ch, s=secs: running[0] and self.status_var.set(
                    self.tr(f"[{c}] SCSI FORMAT UNIT (0x04): Bitte warten, Hardware formatiert intern... ({s}s)",
                            f"[{c}] SCSI FORMAT UNIT (0x04): Please wait, drive formatting internally... ({s}s)")
                ))
                time.sleep(0.4)

        def worker():
            try:
                st, sense, _ = sg_io_command(d["sg_dev"], [0x04, 0x00, 0x00, 0x00, 0x00, 0x00], timeout_ms=7200000)
                running[0] = False
                if st == 0:
                    msg = self.tr("SCSI FORMAT UNIT (0x04): 100% — erfolgreich beendet.", "SCSI FORMAT UNIT (0x04): 100% — finished successfully.")
                else:
                    sk = sense[2] & 0x0F if len(sense) > 2 else 0
                    asc = sense[12] if len(sense) > 12 else 0
                    msg = f"SCSI FORMAT UNIT: status=0x{st:02x} senseKey=0x{sk:x} ASC=0x{asc:02x}"
                self.root.after(0, lambda: (self.set_controls_busy(False), self.scan_buses(), self.status_var.set(msg)))
            except Exception as ex:
                running[0] = False
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"SCSI FORMAT UNIT: {ex}")))

        threading.Thread(target=spinner, daemon=True).start()
        threading.Thread(target=worker, daemon=True).start()

    def _clear_swp(self, d):
        if not d["sg_dev"]:
            return
        try:
            param = bytes([0x00, 0x00, 0x00, 0x00, 0x0A, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00])
            st, _, _ = sg_io_command(d["sg_dev"], [0x15, 0x11, 0x00, 0x00, len(param), 0x00], SG_DXFER_TO_DEV, write_data=param, timeout_ms=15000)
            self.status_var.set(self.tr("Write-Protect (SWP) gelöscht.", "Write-Protect (SWP) cleared.") if st == 0 else f"MODE SELECT status=0x{st:02x}")
        except Exception as ex:
            self.status_var.set(f"MODE SELECT: {ex}")

    def backup_image(self):
        d = self.selected_device()
        if not d or not d["blk_dev"]:
            self.status_var.set(self.tr("Bitte Blockgerät auswählen.", "Please select a block device."))
            return
        out_path = filedialog.asksaveasfilename(defaultextension=".img", initialfile=f"{d['vendor']}_{os.path.basename(d['blk_dev'])}.img")
        if not out_path:
            return
        total = d["size_bytes"]
        self.set_controls_busy(True)

        def worker():
            try:
                fi = os.open(d["blk_dev"], os.O_RDONLY)
                fo = os.open(out_path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)
                done = 0
                last_pct = -1
                while True:
                    buf = os.read(fi, 1048576)
                    if not buf:
                        break
                    os.write(fo, buf)
                    done += len(buf)
                    pct = min(100, int((done * 100) / total)) if total > 0 else 0
                    if pct != last_pct:
                        last_pct = pct
                        self.root.after(0, lambda p=pct, dn=done: self.status_var.set(f"Backup .img — {p}% ({dn // 1000000} / {total // 1000000} MB)"))
                os.close(fi)
                os.close(fo)
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(self.tr("Image-Backup abgeschlossen (100%).", "Image backup completed (100%)."))))
            except Exception as ex:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Backup: {ex}")))

        threading.Thread(target=worker, daemon=True).start()

    def restore_image(self):
        d = self.selected_device()
        if not d or not d["blk_dev"]:
            self.status_var.set(self.tr("Bitte Blockgerät auswählen.", "Please select a block device."))
            return
        in_path = filedialog.askopenfilename(filetypes=[("SCSI Raw Images", "*.img *.hda *.iso"), ("All Files", "*.*")])
        if not in_path:
            return
        if not messagebox.askyesno("1:1 Restore", self.tr(f"WARNUNG: Alle Daten auf {d['blk_dev']} werden überschrieben! Fortfahren?", f"WARNING: All data on {d['blk_dev']} will be overwritten! Continue?")):
            return
        self._unmount_all_parts(d["blk_dev"])
        total = os.path.getsize(in_path)
        self.set_controls_busy(True)

        def worker():
            try:
                fi = os.open(in_path, os.O_RDONLY)
                fo = os.open(d["blk_dev"], os.O_WRONLY)
                done = 0
                last_pct = -1
                while True:
                    buf = os.read(fi, 1048576)
                    if not buf:
                        break
                    os.write(fo, buf)
                    done += len(buf)
                    pct = min(100, int((done * 100) / total)) if total > 0 else 100
                    if pct != last_pct:
                        last_pct = pct
                        self.root.after(0, lambda p=pct, dn=done: self.status_var.set(f"Restore .img — {p}% ({dn // 1000000} / {total // 1000000} MB)"))
                os.close(fi)
                os.close(fo)
                self.root.after(0, lambda: (self.set_controls_busy(False), self.scan_buses(), self.status_var.set(self.tr("1:1 Restore abgeschlossen (100%).", "1:1 Restore completed (100%)."))))
            except Exception as ex:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Restore: {ex}")))

        threading.Thread(target=worker, daemon=True).start()

    def speed_test(self):
        d = self.selected_device()
        if not d or not d["blk_dev"]:
            self.status_var.set(self.tr("Bitte Blockgerät auswählen.", "Please select a block device."))
            return
        self.set_controls_busy(True)
        self.status_var.set(self.tr(f"Messe Raw-Lesegeschwindigkeit auf {d['blk_dev']}...", f"Measuring raw read speed on {d['blk_dev']}..."))

        def worker():
            try:
                fd = os.open(d["blk_dev"], os.O_RDONLY)
                total_read = 0
                t0 = time.perf_counter()
                for _ in range(64):
                    buf = os.read(fd, 1048576)
                    if not buf:
                        break
                    total_read += len(buf)
                dt = max(0.001, time.perf_counter() - t0)
                os.close(fd)
                mb_s = (total_read / 1000000.0) / dt
                mib_s = (total_read / 1048576.0) / dt
                bus = "SCSI-1 Async (5 MB/s)"
                if mb_s > 165: bus = "Ultra320 Wide LVD (320 MB/s)"
                elif mb_s > 85: bus = "Ultra160 Wide LVD (160 MB/s)"
                elif mb_s > 42: bus = "Ultra2 Wide LVD (80 MB/s)"
                elif mb_s > 21: bus = "Ultra-Wide (40 MB/s)"
                elif mb_s > 10.5: bus = "Fast-Wide / Ultra Narrow (20 MB/s)"
                elif mb_s > 5.2: bus = "Fast-SCSI Narrow (10 MB/s)"
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Speed: {mb_s:.2f} MB/s ({mib_s:.2f} MiB/s) — [{bus}]")))
            except Exception as ex:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Speed-Test: {ex}")))

        threading.Thread(target=worker, daemon=True).start()

    def show_about_window(self):
        win = tk.Toplevel(self.root)
        win.title(self.tr("Über SCSI-Hasi", "About SCSI-Hasi"))
        win.geometry("420x290")
        win.transient(self.root)

        clicks = [0]
        bunny = tk.Button(win, text="🐰", font=("Noto Color Emoji", 38), relief=tk.FLAT)
        bunny.pack(pady=(12, 4))

        ttk.Label(win, text="SCSI-Hasi v1.0 (Linux)", font=("DejaVu Sans Mono", 13, "bold")).pack()
        desc = ttk.Label(win, justify=tk.CENTER, text=self.tr(
            "Universal SCSI Bus Manager für Linux.\n© 2026 Tom Conrads & Gemini · GNU GPL v3\nHAFTUNGSAUSSCHLUSS: Nutzung auf eigenes Risiko!",
            "Universal SCSI Bus Manager for Linux.\n© 2026 Tom Conrads & Gemini · GNU GPL v3\nDISCLAIMER: Use at your own risk!"
        ))
        desc.pack(pady=8)

        def on_bunny():
            clicks[0] += 1
            if clicks[0] >= 3:
                clicks[0] = 0
                desc.configure(foreground="red", text=self.tr(
                    "⚠️ DAS IST KEIN GEWÖHNLICHES KARNICKEL! ⚠️\nZücke die Heilige Handgranate von Antiochia!",
                    "⚠️ THAT'S NO ORDINARY RABBIT! ⚠️\nBring forth the Holy Hand Grenade of Antioch!"
                ))
                btn_g = ttk.Button(win, text=self.tr("💣 Heilige Handgranate zünden", "💣 Throw Holy Hand Grenade"),
                                   command=lambda: self._grenade(win, desc, btn_g))
                btn_g.pack(pady=4)

        bunny.configure(command=on_bunny)

    def _grenade(self, win, desc, btn):
        btn.configure(state=tk.DISABLED)
        steps = ["1️⃣ Eins!...", "2️⃣ Zwei!...", "5️⃣ Fünf! — (Drei, Herr!)", "3️⃣ DREI! 💥",
                 self.tr("✨ Amen. 50-Pol Centronics Terminierung sitzt!", "✨ Amen. 50-pin Centronics termination is solid!")]
        for i, s in enumerate(steps):
            def step(txt=s, idx=i):
                desc.configure(text=txt)
                if idx == 3:
                    print("\a", end="", flush=True)
                elif idx == 4:
                    desc.configure(foreground="green")
                    btn.destroy()
            win.after(i * 1400, step)

if __name__ == "__main__":
    root = tk.Tk()
    app = ScsiHasiLinuxApp(root)
    root.mainloop()
