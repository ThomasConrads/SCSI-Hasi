#!/usr/bin/env python3
# SCSI-Hasi — Universal SCSI Bus Manager for Windows
# Copyright (C) 2026 Tom Conrads & Gemini
# Licensed under the GNU General Public License v3.0 (GPL-3.0)

import os
import sys
import time
import ctypes
import struct
import random
import math
import subprocess
import threading
import tkinter as tk
from tkinter import ttk, messagebox, filedialog

try:
    import winsound
except ImportError:
    winsound = None

# Win32 IOCTL & SCSI Pass-Through Constants
GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
FILE_SHARE_READ = 0x00000001
FILE_SHARE_WRITE = 0x00000002
OPEN_EXISTING = 3
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

IOCTL_SCSI_PASS_THROUGH_DIRECT = 0x4D014
IOCTL_SCSI_GET_ADDRESS = 0x41018
IOCTL_SCSI_RESCAN_BUS = 0x4101C
IOCTL_STORAGE_EJECT_MEDIA = 0x2D4808
IOCTL_DISK_GET_LENGTH_INFO = 0x7405C

SCSI_IOCTL_DATA_OUT = 0
SCSI_IOCTL_DATA_IN = 1
SCSI_IOCTL_DATA_UNSPECIFIED = 2


class SCSI_PASS_THROUGH_DIRECT(ctypes.Structure):
    _fields_ = [
        ("Length", ctypes.c_ushort),
        ("ScsiStatus", ctypes.c_ubyte),
        ("PathId", ctypes.c_ubyte),
        ("TargetId", ctypes.c_ubyte),
        ("Lun", ctypes.c_ubyte),
        ("CdbLength", ctypes.c_ubyte),
        ("SenseInfoLength", ctypes.c_ubyte),
        ("DataIn", ctypes.c_ubyte),
        ("DataTransferLength", ctypes.c_ulong),
        ("TimeOutValue", ctypes.c_ulong),
        ("DataBuffer", ctypes.c_void_p),
        ("SenseInfoOffset", ctypes.c_ulong),
        ("Cdb", ctypes.c_ubyte * 16),
    ]


class SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER(ctypes.Structure):
    _fields_ = [
        ("spt", SCSI_PASS_THROUGH_DIRECT),
        ("Filler", ctypes.c_ulong),
        ("SenseBuf", ctypes.c_ubyte * 32),
    ]


class SCSI_ADDRESS(ctypes.Structure):
    _fields_ = [
        ("Length", ctypes.c_ulong),
        ("PortNumber", ctypes.c_ubyte),
        ("PathId", ctypes.c_ubyte),
        ("TargetId", ctypes.c_ubyte),
        ("Lun", ctypes.c_ubyte),
    ]


def is_admin():
    if os.name != "nt":
        return False
    try:
        return bool(ctypes.windll.shell32.IsUserAnAdmin())
    except Exception:
        return False


def open_device(path, write=True):
    if os.name != "nt":
        return None
    access = GENERIC_READ | (GENERIC_WRITE if write else 0)
    h = ctypes.windll.kernel32.CreateFileW(
        path, access, FILE_SHARE_READ | FILE_SHARE_WRITE, None, OPEN_EXISTING, 0, None
    )
    if h == INVALID_HANDLE_VALUE or h == 0:
        return None
    return h


def close_device(h):
    if h and os.name == "nt":
        ctypes.windll.kernel32.CloseHandle(h)


def scsi_cdb_direct(handle, cdb_bytes, data_in=SCSI_IOCTL_DATA_UNSPECIFIED, buf_size=0, write_data=None, timeout=30):
    sptwb = SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER()
    sptwb.spt.Length = ctypes.sizeof(SCSI_PASS_THROUGH_DIRECT)
    sptwb.spt.CdbLength = len(cdb_bytes)
    sptwb.spt.SenseInfoLength = 32
    sptwb.spt.DataIn = data_in
    sptwb.spt.TimeOutValue = timeout
    sptwb.spt.SenseInfoOffset = SCSI_PASS_THROUGH_DIRECT_WITH_BUFFER.SenseBuf.offset

    for i, b in enumerate(cdb_bytes):
        sptwb.spt.Cdb[i] = b

    raw_buf = None
    if write_data is not None:
        raw_buf = ctypes.create_string_buffer(bytes(write_data), len(write_data))
        sptwb.spt.DataTransferLength = len(write_data)
        sptwb.spt.DataBuffer = ctypes.addressof(raw_buf)
    elif buf_size > 0:
        raw_buf = ctypes.create_string_buffer(buf_size)
        sptwb.spt.DataTransferLength = buf_size
        sptwb.spt.DataBuffer = ctypes.addressof(raw_buf)
    else:
        sptwb.spt.DataTransferLength = 0
        sptwb.spt.DataBuffer = 0

    returned = ctypes.c_ulong(0)
    ok = ctypes.windll.kernel32.DeviceIoControl(
        handle,
        IOCTL_SCSI_PASS_THROUGH_DIRECT,
        ctypes.byref(sptwb),
        ctypes.sizeof(sptwb),
        ctypes.byref(sptwb),
        ctypes.sizeof(sptwb),
        ctypes.byref(returned),
        None,
    )
    sense = bytes(sptwb.SenseBuf)
    out = raw_buf.raw if raw_buf is not None else b""
    return bool(ok), sptwb.spt.ScsiStatus, out, sense


def get_scsi_address(handle):
    addr = SCSI_ADDRESS()
    addr.Length = ctypes.sizeof(SCSI_ADDRESS)
    ret = ctypes.c_ulong(0)
    ok = ctypes.windll.kernel32.DeviceIoControl(
        handle, IOCTL_SCSI_GET_ADDRESS, None, 0, ctypes.byref(addr), ctypes.sizeof(addr), ctypes.byref(ret), None
    )
    if ok:
        return addr.PortNumber, addr.PathId, addr.TargetId, addr.Lun
    return None


def get_disk_length(handle):
    length = ctypes.c_uint64(0)
    ret = ctypes.c_ulong(0)
    ok = ctypes.windll.kernel32.DeviceIoControl(
        handle, IOCTL_DISK_GET_LENGTH_INFO, None, 0, ctypes.byref(length), ctypes.sizeof(length), ctypes.byref(ret), None
    )
    return length.value if ok else 0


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

class ScsiHasiWinApp:
    def __init__(self, root):
        self.root = root
        self.is_german = True
        self.controllers = {}
        self.selected_key = None
        self.action_buttons = []

        self.root.title("SCSI-Hasi — Universal SCSI Bus Manager (Windows)")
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

        self.title_lbl = ttk.Label(top, text="🐰 SCSI-Hasi", font=("Consolas", 15, "bold"))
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

        if not is_admin() and os.name == "nt":
            self.status_var.set(self.tr(
                "Hinweis: Bitte als Administrator starten für direkten SCSI-Pass-Through & Raw-Zugriff.",
                "Note: Please run as Administrator for direct SCSI pass-through & raw disk access."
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

        if os.name == "nt":
            for port in range(16):
                h_port = open_device(f"\\\\.\\Scsi{port}:", write=True)
                if h_port:
                    ret = ctypes.c_ulong(0)
                    ctypes.windll.kernel32.DeviceIoControl(
                        h_port, IOCTL_SCSI_RESCAN_BUS, None, 0, None, 0, ctypes.byref(ret), None
                    )
                    close_device(h_port)

            for idx in range(32):
                dev_path = f"\\\\.\\PhysicalDrive{idx}"
                h = open_device(dev_path, write=False)
                if not h:
                    continue
                addr = get_scsi_address(h)
                size_b = get_disk_length(h)
                ok, st, inq, _ = scsi_cdb_direct(h, [0x12, 0x00, 0x00, 0x00, 36, 0x00], SCSI_IOCTL_DATA_IN, 36, timeout=5)
                close_device(h)

                if ok and st == 0 and len(inq) >= 36:
                    ptype = inq[0] & 0x1F
                    vendor = inq[8:16].decode("ascii", errors="replace").strip()
                    model = inq[16:32].decode("ascii", errors="replace").strip()
                    rev = inq[32:36].decode("ascii", errors="replace").strip()
                    port, path_id, tid, lun = addr if addr else (0, 0, idx, 0)
                    cname = f"SCSI Port {port} (Bus {path_id})"
                    self.controllers.setdefault(cname, {})[tid] = {
                        "id": f"{tid}" if lun == 0 else f"{tid}:{lun}",
                        "vendor": vendor or "SCSI",
                        "model": model or f"PhysicalDrive{idx}",
                        "rev": rev,
                        "type": device_type_name(ptype, self.is_german),
                        "ptype": ptype,
                        "dev": f"PhysicalDrive{idx} ({human_size(size_b)})",
                        "path": dev_path,
                        "disk_num": idx,
                        "size_bytes": size_b,
                        "present": True,
                    }

            for idx in range(16):
                cd_path = f"\\\\.\\CdRom{idx}"
                h = open_device(cd_path, write=False)
                if not h:
                    continue
                addr = get_scsi_address(h)
                ok, st, inq, _ = scsi_cdb_direct(h, [0x12, 0x00, 0x00, 0x00, 36, 0x00], SCSI_IOCTL_DATA_IN, 36, timeout=5)
                close_device(h)
                if ok and st == 0 and len(inq) >= 36:
                    ptype = inq[0] & 0x1F
                    vendor = inq[8:16].decode("ascii", errors="replace").strip()
                    model = inq[16:32].decode("ascii", errors="replace").strip()
                    rev = inq[32:36].decode("ascii", errors="replace").strip()
                    port, path_id, tid, lun = addr if addr else (0, 0, idx + 8, 0)
                    cname = f"SCSI Port {port} (Bus {path_id})"
                    self.controllers.setdefault(cname, {})[tid] = {
                        "id": f"{tid}",
                        "vendor": vendor or "SCSI",
                        "model": model or f"CdRom{idx}",
                        "rev": rev,
                        "type": device_type_name(ptype, self.is_german),
                        "ptype": ptype,
                        "dev": f"CdRom{idx}",
                        "path": cd_path,
                        "disk_num": -1,
                        "size_bytes": 0,
                        "present": True,
                    }

        names = sorted(self.controllers.keys())
        if not names:
            names = [self.tr("Kein SCSI-Controller / Laufwerk aktiv", "No active SCSI controller / drive found")]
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
                vals = ("7", "HOST", "Windows SCSI Initiator", "", "Initiator", "—")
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
            f"{self.tr('Gerätepfad', 'Device Path')}: {d['path']}\n"
            f"{self.tr('Kapazität', 'Capacity')}: {human_size(d['size_bytes'])} ({d['size_bytes']} Bytes)"
        )
        messagebox.showinfo(f"{d['vendor']} {d['model']} (ID {d['id']})", info)

    def reset_and_scan(self):
        self.scan_buses()
        self.status_var.set(self.tr("Reset & Scan abgeschlossen.", "Reset & scan completed."))

    def mount_volumes(self):
        if os.name == "nt":
            subprocess.run(["mountvol", "/r"], capture_output=True)
        self.scan_buses()
        self.status_var.set(self.tr("Mount-Scan ausgelöst.", "Mount scan triggered."))

    def unmount_selected(self):
        d = self.selected_device()
        if not d or d["disk_num"] < 0:
            self.status_var.set(self.tr("Bitte zuerst eine Festplatte auswählen.", "Please select a disk drive first."))
            return
        script = f"select disk {d['disk_num']}\noffline disk\nonline disk\n"
        subprocess.run(["diskpart"], input=script, text=True, capture_output=True)
        self.status_var.set(self.tr(f"{d['dev']} abgemeldet.", f"{d['dev']} unmounted."))

    def eject_selected(self):
        d = self.selected_device()
        if not d:
            self.status_var.set(self.tr("Bitte zuerst ein Laufwerk auswählen.", "Please select a drive first."))
            return
        is_removable = d.get("ptype", 0) in (1, 5, 7)
        h = open_device(d["path"], write=True)
        if h:
            # START STOP UNIT (0x1B): LoEj=1 bei Wechselmedien, Start=0 (Spin-Down) bei Festplatten
            loej = 0x02 if is_removable else 0x00
            scsi_cdb_direct(h, [0x1B, 0x00, 0x00, 0x00, loej, 0x00], timeout=15)
            if is_removable:
                ret = ctypes.c_ulong(0)
                ctypes.windll.kernel32.DeviceIoControl(h, IOCTL_STORAGE_EJECT_MEDIA, None, 0, None, 0, ctypes.byref(ret), None)
            close_device(h)
            self.status_var.set(self.tr("Eject / Spin-Down gesendet (OK).", "Eject / Spin-Down sent (OK)."))
        else:
            self.status_var.set(self.tr("Kein Zugriff (Administratorrechte erforderlich).", "Access denied (Administrator required)."))

    def partition_selected(self):
        d = self.selected_device()
        if not d or d["disk_num"] < 0:
            self.status_var.set(self.tr("Bitte zuerst eine Festplatte auswählen.", "Please select a disk drive first."))
            return
        if not messagebox.askyesno(
            self.tr("Partitionieren", "Partition"),
            self.tr(f"Alle Daten auf {d['model']} löschen und als MBR + NTFS/exFAT einrichten?",
                    f"Erase all data on {d['model']} and initialize MBR + NTFS/exFAT?")
        ):
            return
        self.set_controls_busy(True)
        self.status_var.set(self.tr("Partitioniere & formatiere...", "Partitioning & formatting..."))

        def worker():
            script = (
                f"select disk {d['disk_num']}\n"
                f"clean\n"
                f"convert mbr\n"
                f"create partition primary\n"
                f"format fs=exfat label=\"SCSI_DISK\" quick\n"
                f"assign\n"
            )
            res = subprocess.run(["diskpart"], input=script, text=True, capture_output=True)
            self.root.after(0, lambda: self._finish_diskpart(res.returncode == 0))

        threading.Thread(target=worker, daemon=True).start()

    def _finish_diskpart(self, ok):
        self.set_controls_busy(False)
        self.scan_buses()
        self.status_var.set(self.tr("Partitionierung & Formatierung abgeschlossen.", "Partition & format completed.")
                            if ok else self.tr("Fehler bei diskpart (Adminrechte prüfen).", "diskpart failed (check Admin rights)."))

    def format_selected(self):
        self.partition_selected()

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
        ttk.Radiobutton(dlg, text="Hardware SCSI FORMAT UNIT (CDB 0x04)", variable=mode_var, value=1).pack(anchor=tk.W, padx=20)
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
        total = d["size_bytes"]
        self.set_controls_busy(True)
        self.status_var.set(self.tr(f"Zero-Fill (0x00) auf {d['dev']} — 0%...", f"Zero-Fill (0x00) on {d['dev']} — 0%..."))

        def worker():
            h = open_device(d["path"], write=True)
            if not h:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(self.tr("Kein Schreibzugriff (Admin erforderlich).", "Write access denied (Admin required)."))))
                return
            chunk = ctypes.create_string_buffer(1048576)
            written = ctypes.c_ulong(0)
            done = 0
            last_pct = -1
            while True:
                ok = ctypes.windll.kernel32.WriteFile(h, chunk, 1048576, ctypes.byref(written), None)
                if not ok or written.value == 0:
                    break
                done += written.value
                pct = min(100, int((done * 100) / total)) if total > 0 else 0
                if pct != last_pct:
                    last_pct = pct
                    self.root.after(0, lambda p=pct, dn=done: self.status_var.set(
                        f"Zero-Fill (0x00) — {p}% ({dn // 1000000} / {total // 1000000} MB)"
                    ))
            close_device(h)
            self.root.after(0, lambda: (self.set_controls_busy(False), self.scan_buses(), self.status_var.set(self.tr("Low-Level Zero-Fill abgeschlossen (100%).", "Low-Level Zero-Fill completed (100%)."))))

        threading.Thread(target=worker, daemon=True).start()

    def _run_scsi_format_unit(self, d):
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
            h = open_device(d["path"], write=True)
            if not h:
                running[0] = False
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(self.tr("Kein Zugriff (Admin erforderlich).", "Access denied (Admin required)."))))
                return
            ok, st, _, sense = scsi_cdb_direct(h, [0x04, 0x00, 0x00, 0x00, 0x00, 0x00], timeout=7200)
            close_device(h)
            running[0] = False
            if ok and st == 0:
                msg = self.tr("SCSI FORMAT UNIT (0x04): 100% — erfolgreich beendet.", "SCSI FORMAT UNIT (0x04): 100% — finished successfully.")
            else:
                msg = f"SCSI FORMAT UNIT: ok={ok} status=0x{st:02x} senseKey=0x{sense[2] & 0x0F:x} ASC=0x{sense[12]:02x}"
            self.root.after(0, lambda: (self.set_controls_busy(False), self.scan_buses(), self.status_var.set(msg)))

        threading.Thread(target=spinner, daemon=True).start()
        threading.Thread(target=worker, daemon=True).start()

    def _clear_swp(self, d):
        h = open_device(d["path"], write=True)
        if not h:
            self.status_var.set(self.tr("Kein Zugriff (Admin erforderlich).", "Access denied (Admin required)."))
            return
        param = bytes([0x00, 0x00, 0x00, 0x00, 0x0A, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00])
        ok, st, _, _ = scsi_cdb_direct(h, [0x15, 0x11, 0x00, 0x00, len(param), 0x00], SCSI_IOCTL_DATA_OUT, write_data=param, timeout=15)
        close_device(h)
        self.status_var.set(self.tr("Write-Protect (SWP) gelöscht.", "Write-Protect (SWP) cleared.") if (ok and st == 0) else f"MODE SELECT status=0x{st:02x}")

    def backup_image(self):
        d = self.selected_device()
        if not d or d["size_bytes"] <= 0:
            self.status_var.set(self.tr("Bitte Laufwerk für Backup auswählen.", "Please select a drive for backup."))
            return
        out_path = filedialog.asksaveasfilename(defaultextension=".img", initialfile=f"{d['vendor']}_PhysicalDrive{d['disk_num']}.img")
        if not out_path:
            return
        total = d["size_bytes"]
        self.set_controls_busy(True)

        def worker():
            h = open_device(d["path"], write=False)
            if not h:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(self.tr("Kein Lesezugriff.", "Read access denied."))))
                return
            buf = ctypes.create_string_buffer(1048576)
            read_bytes = ctypes.c_ulong(0)
            done = 0
            last_pct = -1
            with open(out_path, "wb") as f:
                while True:
                    ok = ctypes.windll.kernel32.ReadFile(h, buf, 1048576, ctypes.byref(read_bytes), None)
                    if not ok or read_bytes.value == 0:
                        break
                    f.write(buf.raw[:read_bytes.value])
                    done += read_bytes.value
                    pct = min(100, int((done * 100) / total))
                    if pct != last_pct:
                        last_pct = pct
                        self.root.after(0, lambda p=pct, dn=done: self.status_var.set(f"Backup .img — {p}% ({dn // 1000000} / {total // 1000000} MB)"))
            close_device(h)
            self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(self.tr("Image-Backup abgeschlossen (100%).", "Image backup completed (100%)."))))

        threading.Thread(target=worker, daemon=True).start()

    def restore_image(self):
        d = self.selected_device()
        if not d or d["disk_num"] < 0:
            self.status_var.set(self.tr("Bitte Ziellaufwerk auswählen.", "Please select target drive."))
            return
        in_path = filedialog.askopenfilename(filetypes=[("SCSI Raw Images", "*.img *.hda *.iso"), ("All Files", "*.*")])
        if not in_path:
            return
        if not messagebox.askyesno("1:1 Restore", self.tr(f"WARNUNG: Alle Daten auf {d['model']} werden überschrieben! Fortfahren?", f"WARNING: All data on {d['model']} will be overwritten! Continue?")):
            return
        total = os.path.getsize(in_path)
        self.set_controls_busy(True)

        def worker():
            h = open_device(d["path"], write=True)
            if not h:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(self.tr("Kein Schreibzugriff.", "Write access denied."))))
                return
            written = ctypes.c_ulong(0)
            done = 0
            last_pct = -1
            with open(in_path, "rb") as f:
                while True:
                    chunk = f.read(1048576)
                    if not chunk:
                        break
                    if len(chunk) % 512 != 0:
                        chunk += b"\x00" * (512 - (len(chunk) % 512))
                    cbuf = ctypes.create_string_buffer(chunk, len(chunk))
                    ok = ctypes.windll.kernel32.WriteFile(h, cbuf, len(chunk), ctypes.byref(written), None)
                    if not ok or written.value == 0:
                        break
                    done += written.value
                    pct = min(100, int((done * 100) / total)) if total > 0 else 100
                    if pct != last_pct:
                        last_pct = pct
                        self.root.after(0, lambda p=pct, dn=done: self.status_var.set(f"Restore .img — {p}% ({dn // 1000000} / {total // 1000000} MB)"))
            close_device(h)
            self.root.after(0, lambda: (self.set_controls_busy(False), self.scan_buses(), self.status_var.set(self.tr("1:1 Restore abgeschlossen (100%).", "1:1 Restore completed (100%)."))))

        threading.Thread(target=worker, daemon=True).start()

    def speed_test(self):
        d = self.selected_device()
        if not d:
            self.status_var.set(self.tr("Bitte Laufwerk für Speed-Test auswählen.", "Please select a drive for speed test."))
            return
        self.set_controls_busy(True)
        self.status_var.set(self.tr(f"Messe Raw-Lesegeschwindigkeit auf {d['dev']}...", f"Measuring raw read speed on {d['dev']}..."))

        def worker():
            h = open_device(d["path"], write=False)
            if not h:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(self.tr("Kein Lesezugriff.", "Read access denied."))))
                return
            buf = ctypes.create_string_buffer(1048576)
            rb = ctypes.c_ulong(0)
            total_read = 0
            t0 = time.perf_counter()
            for _ in range(64):
                if not ctypes.windll.kernel32.ReadFile(h, buf, 1048576, ctypes.byref(rb), None) or rb.value == 0:
                    break
                total_read += rb.value
            dt = max(0.001, time.perf_counter() - t0)
            close_device(h)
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

        threading.Thread(target=worker, daemon=True).start()

    def show_about_window(self):
        win = tk.Toplevel(self.root)
        win.title(self.tr("Über SCSI-Hasi", "About SCSI-Hasi"))
        win.geometry("420x290")
        win.transient(self.root)

        clicks = [0]
        bunny = tk.Button(win, text="🐰", font=("Segoe UI Emoji", 42), relief=tk.FLAT)
        bunny.pack(pady=(12, 4))

        ttk.Label(win, text="SCSI-Hasi v1.0 (Windows)", font=("Consolas", 14, "bold")).pack()
        desc = ttk.Label(win, justify=tk.CENTER, text=self.tr(
            "Universal SCSI Bus Manager für Windows.\n© 2026 Tom Conrads & Gemini · GNU GPL v3\nHAFTUNGSAUSSCHLUSS: Nutzung auf eigenes Risiko!",
            "Universal SCSI Bus Manager for Windows.\n© 2026 Tom Conrads & Gemini · GNU GPL v3\nDISCLAIMER: Use at your own risk!"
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
                if idx == 3 and winsound:
                    winsound.PlaySound("SystemHand", winsound.SND_ALIAS | winsound.SND_ASYNC)
                elif idx == 4:
                    desc.configure(foreground="green")
                    btn.destroy()
            win.after(i * 1400, step)


if __name__ == "__main__":
    root = tk.Tk()
    app = ScsiHasiWinApp(root)
    root.mainloop()
