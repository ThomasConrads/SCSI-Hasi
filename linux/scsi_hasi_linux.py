#!/usr/bin/env python3
# SCSI-Hasi — Universal SCSI Bus Manager for Linux
# Copyright (C) 2026 Tom Conrads & Gemini
# Licensed under the GNU General Public License v3.0 (GPL-3.0)

import os
import sys
import glob
import json
import time
import fcntl
import ctypes
import shutil
import smtplib
import subprocess
import threading
from email.message import EmailMessage
import tkinter as tk
from tkinter import ttk, messagebox, filedialog

SG_IO = 0x2285
SG_DXFER_NONE = -1
SG_DXFER_TO_DEV = -2
SG_DXFER_FROM_DEV = -3
CONFIG_PATH = "/etc/scsi-hasi.json"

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

def load_bunny_icon(subsample=1):
    base = os.path.dirname(os.path.abspath(__file__))
    candidates = [
        os.path.join(base, "scsi-hasi.png"),
        os.path.join(base, "AppIcon.appiconset", "icon_128x128.png"),
        "/opt/scsi-hasi/scsi-hasi.png",
        "/usr/share/icons/hicolor/128x128/apps/scsi-hasi.png",
    ]
    for path in candidates:
        if os.path.isfile(path):
            try:
                img = tk.PhotoImage(file=path)
                if subsample > 1:
                    img = img.subsample(subsample, subsample)
                return img
            except Exception:
                pass
    return None

def load_mail_cfg():
    default = {"enabled": False, "to": "", "mode": "smtp", "host": "", "port": 587, "user": "", "pass": ""}
    try:
        if os.path.isfile(CONFIG_PATH):
            with open(CONFIG_PATH, "r", encoding="utf-8") as f:
                default.update(json.load(f))
    except Exception:
        pass
    return default

def save_mail_cfg(cfg):
    try:
        with open(CONFIG_PATH, "w", encoding="utf-8") as f:
            json.dump(cfg, f, indent=2)
    except Exception:
        pass

def send_report_email(cfg, subject, body):
    to_addr = (cfg.get("to") or "").strip()
    if not to_addr:
        return False, "Keine Empfänger-Adresse"
    msg = EmailMessage()
    msg["Subject"] = subject
    msg["From"] = (cfg.get("user") or "").strip() or f"scsi-hasi@{os.uname().nodename}"
    msg["To"] = to_addr
    msg.set_content(body)
    try:
        if cfg.get("mode") == "local" or not (cfg.get("host") or "").strip():
            for bin_name in ("sendmail", "msmtp"):
                b = shutil.which(bin_name)
                if b:
                    proc = subprocess.run([b, "-t"], input=msg.as_string(), text=True, capture_output=True, timeout=20)
                    return (proc.returncode == 0), (proc.stderr.strip() or "OK")
            return False, "Kein sendmail/msmtp gefunden & kein SMTP-Host eingetragen"
        host = cfg["host"].strip()
        port = int(cfg.get("port") or 587)
        user = (cfg.get("user") or "").strip()
        pw = cfg.get("pass") or ""
        if port == 465:
            with smtplib.SMTP_SSL(host, port, timeout=20) as s:
                if user:
                    s.login(user, pw)
                s.send_message(msg)
        else:
            with smtplib.SMTP(host, port, timeout=20) as s:
                s.starttls()
                if user:
                    s.login(user, pw)
                s.send_message(msg)
        return True, "OK"
    except Exception as ex:
        return False, str(ex)

def query_scsi_smart(sg_dev, de=True):
    lines = []
    if not sg_dev:
        return ""
    try:
        st, _, sdata = sg_io_command(sg_dev, [0x03, 0x00, 0x00, 0x00, 18, 0x00], SG_DXFER_FROM_DEV, buf_size=18, timeout_ms=5000)
        if st == 0 and len(sdata) >= 14:
            sk = sdata[2] & 0x0F
            asc = sdata[12]
            ascq = sdata[13]
            health = "OK (No Sense)" if sk == 0 and asc == 0 else f"Sense Key 0x{sk:X} / ASC 0x{asc:02X} / ASCQ 0x{ascq:02X}"
            lines.append(f"SMART / Sense: {health}")

        st_t, _, tdata = sg_io_command(sg_dev, [0x4D, 0x00, 0x4D, 0x00, 0x00, 0x00, 0x00, 0x00, 20, 0x00], SG_DXFER_FROM_DEV, buf_size=20, timeout_ms=5000)
        if st_t == 0 and len(tdata) >= 10 and 0 < tdata[9] < 120:
            lines.append(f"{'Temperatur' if de else 'Temperature'}: {tdata[9]} °C")

        st_c, _, cdata = sg_io_command(sg_dev, [0x4D, 0x00, 0x4E, 0x00, 0x00, 0x00, 0x00, 0x00, 32, 0x00], SG_DXFER_FROM_DEV, buf_size=32, timeout_ms=5000)
        if st_c == 0 and len(cdata) >= 16:
            plen = cdata[7]
            if plen >= 4 and len(cdata) >= 8 + plen:
                cycles = int.from_bytes(cdata[8:8+plen], "big")
                if 0 <= cycles < 10000000:
                    lines.append(f"{'Start/Stop-Zyklen' if de else 'Start/Stop Cycles'}: {cycles}")

        st_p, _, pdata = sg_io_command(sg_dev, [0x4D, 0x00, 0x55, 0x00, 0x00, 0x00, 0x00, 0x00, 24, 0x00], SG_DXFER_FROM_DEV, buf_size=24, timeout_ms=5000)
        if st_p == 0 and len(pdata) >= 16:
            pom = int.from_bytes(pdata[12:16], "big")
            if 0 < pom < 50000000:
                lines.append(f"{'Betriebszeit' if de else 'Power-On Time'}: {pom // 60} h ({pom} min)")

        st_d, _, ddata = sg_io_command(sg_dev, [0x37, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 8, 0x00], SG_DXFER_FROM_DEV, buf_size=8, timeout_ms=5000)
        if st_d == 0 and len(ddata) >= 4:
            glist_cnt = int.from_bytes(ddata[2:4], "big") // 4
            lines.append(f"Grown Defects (G-List): {glist_cnt}")
    except Exception:
        pass
    return ("\n----------------------------------------\n" + "\n".join(lines)) if lines else ""

def resolve_host_hardware_name(host_num, proc_name):
    try:
        real = os.path.realpath(f"/sys/class/scsi_host/host{host_num}")
        for p in reversed(real.split("/")):
            if ":" in p and "." in p and len(p) == 12:
                pci_dir = f"/sys/bus/pci/devices/{p}"
                vid = read_sysfs(os.path.join(pci_dir, "vendor")).lower()
                did = read_sysfs(os.path.join(pci_dir, "device")).lower()
                if vid == "0x117c":
                    if did in ("0x8027", "0x0030"):
                        return "ATTO ExpressPCI UL5D (Ultra320 Dual)"
                    if did in ("0x8013", "0x8014"):
                        return "ATTO ExpressPCI UL4D / UL4S"
                    return f"ATTO SCSI HBA ({did})"
                if vid in ("0x9004", "0x9005"):
                    return f"Adaptec SCSI HBA ({did})"
                if vid == "0x1000":
                    return f"LSI / Broadcom SCSI/SAS ({did})"
                if vid == "0x1077":
                    return f"QLogic Fibre Channel / SCSI ({did})"
                if vid == "0x10df":
                    return f"Emulex Fibre Channel ({did})"
                if vid:
                    return f"PCI SCSI HBA ({vid}:{did})"
    except Exception:
        pass
    return proc_name or f"host{host_num}"

def is_sata_ata_host(host_num):
    try:
        if "/ata" in os.path.realpath(f"/sys/class/scsi_host/host{host_num}"):
            return True
    except Exception:
        pass
    proc = read_sysfs(f"/sys/class/scsi_host/host{host_num}/proc_name").lower()
    return proc in ("ahci", "ata_piix", "sata_nv", "sata_sil", "sata_via", "libata")

def is_usb_or_bridge_host(host_num):
    try:
        real = os.path.realpath(f"/sys/class/scsi_host/host{host_num}")
        if "/usb" in real or "/fw-" in real or "/ieee1394" in real:
            return True
    except Exception:
        pass
    proc = read_sysfs(f"/sys/class/scsi_host/host{host_num}/proc_name").lower()
    return "usb-storage" in proc or "uas" in proc or "sbp2" in proc

def get_lsblk_partitions(blk_name):
    parts = []
    try:
        res = subprocess.run(
            ["lsblk", "-J", "-b", "-o", "NAME,SIZE,FSTYPE,LABEL,MOUNTPOINT", f"/dev/{blk_name}"],
            capture_output=True, text=True, timeout=5
        )
        if res.returncode == 0 and res.stdout.strip():
            data = json.loads(res.stdout)
            bdevs = data.get("blockdevices", [])
            if bdevs:
                for ch in bdevs[0].get("children", []):
                    pname = ch.get("name", "")
                    if not pname:
                        continue
                    mp = ch.get("mountpoint") or ""
                    parts.append({
                        "name": pname,
                        "dev": f"/dev/{pname}",
                        "size": int(ch.get("size") or 0),
                        "fstype": ch.get("fstype") or "Partition",
                        "label": ch.get("label") or "",
                        "mountpoint": mp,
                        "mounted": bool(mp),
                    })
    except Exception:
        pass
    return parts

class ScsiHasiLinuxApp:
    def __init__(self, root):
        self.root = root
        self.is_german = True
        self.controllers = {}
        self.item_lookup = {}
        self.expanded_ids = set()
        self.part_cache = {}
        self.action_buttons = []
        self.busy = False
        self.cancel_flag = False
        self.last_mounts_sig = ""

        self.root.title("SCSI-Hasi — Universal SCSI Bus Manager (Linux)")
        self.root.geometry("1020x595")
        self.root.minsize(920, 520)

        self.build_ui()
        self.update_localization()
        self.scan_buses(trigger_host_scan=True)
        self._start_mount_watcher()

    def tr(self, de, en):
        return de if self.is_german else en

    def build_ui(self):
        top = ttk.Frame(self.root, padding=(12, 10, 12, 6))
        top.pack(fill=tk.X)

        self.win_icon = load_bunny_icon(1)
        if self.win_icon:
            try:
                self.root.iconphoto(True, self.win_icon)
            except Exception:
                pass
        self.header_icon = load_bunny_icon(4)
        if self.header_icon:
            self.icon_lbl = ttk.Label(top, image=self.header_icon, cursor="hand2")
            self.icon_lbl.pack(side=tk.LEFT, padx=(0, 6))
            self.icon_lbl.bind("<Button-1>", lambda e: self.show_about_window())

        self.title_lbl = ttk.Label(top, text="SCSI-Hasi", font=("DejaVu Sans Mono", 14, "bold"), cursor="hand2")
        self.title_lbl.pack(side=tk.LEFT)
        self.title_lbl.bind("<Button-1>", lambda e: self.show_about_window())

        self.ctrl_var = tk.StringVar()
        self.ctrl_combo = ttk.Combobox(top, textvariable=self.ctrl_var, state="readonly", width=48)
        self.ctrl_combo.pack(side=tk.LEFT, padx=10, fill=tk.X, expand=True)
        self.ctrl_combo.bind("<<ComboboxSelected>>", lambda e: self.reload_tree())

        self.btn_hda = ttk.Button(top, text="💾 .hda/.img...", command=self.mount_image_loop)
        self.btn_hda.pack(side=tk.LEFT, padx=(0, 8))

        self.btn_cfg = ttk.Button(top, text="⚙", width=3, command=self.show_settings_window)
        self.btn_cfg.pack(side=tk.RIGHT, padx=(6, 0))
        self.btn_de = ttk.Button(top, text="DE", width=5, command=lambda: self.set_lang(True))
        self.btn_de.pack(side=tk.RIGHT, padx=(4, 0))
        self.btn_en = ttk.Button(top, text="EN", width=5, command=lambda: self.set_lang(False))
        self.btn_en.pack(side=tk.RIGHT)

        mid = ttk.Frame(self.root, padding=(12, 4))
        mid.pack(fill=tk.BOTH, expand=True)

        cols = ("id", "vendor", "model", "rev", "type", "dev")
        self.tree = ttk.Treeview(mid, columns=cols, show="tree headings", selectmode="browse")
        self.tree.column("#0", width=26, stretch=False)
        widths = {"id": 95, "vendor": 125, "model": 265, "rev": 60, "type": 155, "dev": 230}
        for c, w in widths.items():
            self.tree.column(c, width=w, anchor=tk.W)

        vsb = ttk.Scrollbar(mid, orient="vertical", command=self.tree.yview)
        self.tree.configure(yscrollcommand=vsb.set)
        self.tree.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)
        vsb.pack(side=tk.RIGHT, fill=tk.Y)
        self.tree.bind("<Double-1>", lambda e: self.show_inspector())
        self.tree.bind("<<TreeviewOpen>>", self._on_tree_open)
        self.tree.bind("<<TreeviewClose>>", self._on_tree_close)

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

        self.btn_scan = ttk.Button(row1, command=lambda: self.scan_buses(trigger_host_scan=True))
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
            self.btn_hda, self.btn_mount, self.btn_unmount, self.btn_eject,
            self.btn_scan, self.btn_reset, self.btn_part, self.btn_format,
            self.btn_ll, self.btn_speed, self.btn_restore, self.btn_backup
        ]

        bot = ttk.Frame(self.root, padding=(12, 4, 12, 10))
        bot.pack(fill=tk.X)
        self.status_var = tk.StringVar()
        ttk.Label(bot, textvariable=self.status_var, wraplength=650, justify=tk.LEFT).pack(side=tk.LEFT, fill=tk.X, expand=True)
        self.btn_cancel = ttk.Button(bot, text="✕ Abbruch", width=11, state=tk.DISABLED, command=self._request_cancel)
        self.btn_cancel.pack(side=tk.RIGHT, padx=(6, 0))
        self.progress = ttk.Progressbar(bot, mode="indeterminate", length=185)
        self.progress.pack(side=tk.RIGHT)

    def _on_tree_open(self, _e):
        sel = self.tree.focus()
        if sel:
            self.expanded_ids.add(sel)

    def _on_tree_close(self, _e):
        sel = self.tree.focus()
        if sel in self.expanded_ids:
            self.expanded_ids.discard(sel)

    def _start_mount_watcher(self):
        def check():
            if not self.busy:
                try:
                    with open("/proc/mounts", "r", encoding="utf-8", errors="replace") as f:
                        lines = [l for l in f if "/dev/sd" in l or "/dev/sr" in l or "/dev/loop" in l]
                    sig = "".join(sorted(lines))
                    if self.last_mounts_sig and sig != self.last_mounts_sig:
                        self.scan_buses(trigger_host_scan=False, quiet=True)
                    self.last_mounts_sig = sig
                except Exception:
                    pass
            self.root.after(1200, check)
        self.root.after(1200, check)

    def _request_cancel(self):
        self.cancel_flag = True
        self.status_var.set(self.tr("Breche Vorgang ab...", "Aborting operation..."))

    def set_controls_busy(self, busy, cancellable=False):
        self.busy = busy
        if busy:
            self.cancel_flag = False
        self.btn_cancel.configure(state=(tk.NORMAL if (busy and cancellable) else tk.DISABLED))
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
        self.scan_buses(trigger_host_scan=False, quiet=True)

    def update_localization(self):
        self.btn_hda.configure(text=self.tr("💾 .hda/.img öffnen...", "💾 Open .hda/.img..."))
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
        self.btn_cancel.configure(text=self.tr("✕ Abbruch", "✕ Abort"))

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
                "Hinweis: Bitte als root / via Menü-Starter ausführen für SG_IO & Block-Zugriff.",
                "Note: Please run as root / via desktop launcher for SG_IO & raw device access."
            ))
        else:
            self.status_var.set(self.tr(
                "Bereit. Pfeil ▶ öffnet Partitionen · Doppelklick zeigt SCSI & SMART-Details.",
                "Ready. Arrow ▶ expands partitions · Double-click shows SCSI & SMART details."
            ))

    def scan_buses(self, trigger_host_scan=True, quiet=False):
        if not quiet:
            self.status_var.set(self.tr("Scanne SCSI-Busse...", "Scanning SCSI buses..."))
            self.root.update_idletasks()

        if trigger_host_scan:
            for host_dir in sorted(glob.glob("/sys/class/scsi_host/host*")):
                hnum = int(os.path.basename(host_dir).replace("host", ""))
                if is_sata_ata_host(hnum):
                    continue
                try:
                    with open(os.path.join(host_dir, "scan"), "w") as f:
                        f.write("- - -")
                except Exception:
                    pass

        self.controllers = {}
        bridge_devices = []

        for host_dir in sorted(glob.glob("/sys/class/scsi_host/host*")):
            hnum = int(os.path.basename(host_dir).replace("host", ""))
            if is_sata_ata_host(hnum) or is_usb_or_bridge_host(hnum):
                continue
            proc_name = read_sysfs(os.path.join(host_dir, "proc_name")) or f"host{hnum}"
            hw_name = resolve_host_hardware_name(hnum, proc_name)
            cname = f"Host {hnum} — {hw_name}"
            self.controllers[cname] = {"parallel": True, "host": hnum, "hw_name": hw_name, "targets": {}}

        for dev_dir in sorted(glob.glob("/sys/class/scsi_device/*")):
            hctl = os.path.basename(dev_dir)
            parts = hctl.split(":")
            if len(parts) != 4:
                continue
            host, channel, tid, lun = map(int, parts)
            if is_sata_ata_host(host):
                continue

            dev_sys = os.path.join(dev_dir, "device")
            vendor = read_sysfs(os.path.join(dev_sys, "vendor")) or "SCSI"
            model = read_sysfs(os.path.join(dev_sys, "model")) or hctl
            rev = read_sysfs(os.path.join(dev_sys, "rev"))
            ptype_str = read_sysfs(os.path.join(dev_sys, "type"))
            ptype = int(ptype_str) if ptype_str.isdigit() else 0
            ro_str = read_sysfs(os.path.join(dev_sys, "ro"))

            blk_dev = ""
            size_bytes = 0
            partitions = []
            blocks = glob.glob(os.path.join(dev_sys, "block/*"))
            if blocks:
                blk_name = os.path.basename(blocks[0])
                blk_dev = f"/dev/{blk_name}"
                sz_sectors = read_sysfs(os.path.join(blocks[0], "size"))
                if sz_sectors.isdigit():
                    size_bytes = int(sz_sectors) * 512
                partitions = get_lsblk_partitions(blk_name)
                if partitions:
                    for p_it in partitions:
                        if p_it["fstype"] == "Partition" and p_it["name"] in self.part_cache:
                            p_it["fstype"] = self.part_cache[p_it["name"]]["fstype"]
                            p_it["label"] = self.part_cache[p_it["name"]]["label"]
                        elif p_it["fstype"] != "Partition":
                            self.part_cache[p_it["name"]] = {"fstype": p_it["fstype"], "label": p_it["label"]}

            sg_dev = ""
            sgs = glob.glob(os.path.join(dev_sys, "scsi_generic/*"))
            if sgs:
                sg_dev = f"/dev/{os.path.basename(sgs[0])}"

            label_dev = f"{blk_dev} ({human_size(size_bytes)})" if blk_dev else (sg_dev or "—")
            entry = {
                "id": f"{tid}" if lun == 0 else f"{tid}:{lun}",
                "vendor": vendor,
                "model": model,
                "rev": rev,
                "type": device_type_name(ptype, self.is_german),
                "ptype": ptype,
                "dev": label_dev,
                "blk_dev": blk_dev,
                "whole_dev": blk_dev,
                "sg_dev": sg_dev or blk_dev,
                "size_bytes": size_bytes,
                "hctl": hctl,
                "ro": ro_str == "1",
                "partitions": partitions,
                "is_partition": False,
                "present": True,
            }

            if is_usb_or_bridge_host(host):
                entry["id"] = f"#{len(bridge_devices)}"
                entry["type"] = f"{entry['type']} (USB/Bridge)"
                bridge_devices.append(entry)
            else:
                proc_name = read_sysfs(f"/sys/class/scsi_host/host{host}/proc_name") or f"host{host}"
                hw_name = resolve_host_hardware_name(host, proc_name)
                cname = f"Host {host} — {hw_name}"
                self.controllers.setdefault(cname, {"parallel": True, "host": host, "hw_name": hw_name, "targets": {}})
                self.controllers[cname]["targets"][tid] = entry

        for loop_dev in sorted(glob.glob("/dev/loop[0-9]*")):
            backing = read_sysfs(f"/sys/block/{os.path.basename(loop_dev)}/loop/backing_file")
            if backing:
                bname = os.path.basename(loop_dev)
                sz = int(read_sysfs(f"/sys/block/{bname}/size") or 0) * 512
                parts = get_lsblk_partitions(bname)
                bridge_devices.append({
                    "id": "LOOP",
                    "vendor": "BlueSCSI",
                    "model": os.path.basename(backing),
                    "rev": "IMG",
                    "type": self.tr("SD-Image (.hda/.img)", "SD Image (.hda/.img)"),
                    "ptype": 0,
                    "dev": f"{loop_dev} ({human_size(sz)})",
                    "blk_dev": loop_dev,
                    "whole_dev": loop_dev,
                    "sg_dev": "",
                    "size_bytes": sz,
                    "hctl": backing,
                    "ro": False,
                    "partitions": parts,
                    "is_partition": False,
                    "present": True,
                })

        if bridge_devices:
            self.controllers["USB / FireWire / BlueSCSI .hda Images"] = {
                "parallel": False,
                "host": -1,
                "hw_name": "Bridges & Images",
                "targets": {i: d for i, d in enumerate(bridge_devices)}
            }

        names = list(self.controllers.keys())
        if not names:
            names = [self.tr("Kein SCSI-Controller gefunden", "No SCSI controller found")]
        self.ctrl_combo["values"] = names
        if self.ctrl_var.get() not in names:
            self.ctrl_var.set(names[0])
        self.reload_tree()
        if not quiet:
            self.status_var.set(self.tr("Bus-Scan abgeschlossen.", "Bus scan completed."))

    def reload_tree(self):
        prev_sel = self.tree.selection()
        prev_iid = prev_sel[0] if prev_sel else None

        for item in self.tree.get_children():
            self.tree.delete(item)
        self.item_lookup = {}

        cname = self.ctrl_var.get()
        cinfo = self.controllers.get(cname)
        if not cinfo:
            return

        tmap = cinfo["targets"]
        if cinfo["parallel"]:
            for tid in sorted(set(range(16)) | set(tmap.keys())):
                iid = f"id_{tid}"
                if tid == 7 and tid not in tmap:
                    vals = ("7", "HOST", cinfo["hw_name"], "", "Initiator", "—")
                    self.tree.insert("", tk.END, iid=iid, values=vals)
                elif tid in tmap:
                    d = tmap[tid]
                    self.item_lookup[iid] = d
                    vals = (d["id"], d["vendor"], d["model"], d["rev"], d["type"], d["dev"])
                    self.tree.insert("", tk.END, iid=iid, open=(iid in self.expanded_ids), values=vals)
                    self._insert_partitions(iid, d)
                else:
                    vals = (str(tid), "—", self.tr("Kein Gerät", "No Device"), "", "", "")
                    self.tree.insert("", tk.END, iid=iid, values=vals)
        else:
            for idx, d in tmap.items():
                iid = f"br_{idx}"
                self.item_lookup[iid] = d
                vals = (d["id"], d["vendor"], d["model"], d["rev"], d["type"], d["dev"])
                self.tree.insert("", tk.END, iid=iid, open=(iid in self.expanded_ids), values=vals)
                self._insert_partitions(iid, d)

        if prev_iid and self.tree.exists(prev_iid):
            self.tree.selection_set(prev_iid)

    def _insert_partitions(self, parent_iid, dev_dict):
        for p in dev_dict.get("partitions", []):
            piid = f"{parent_iid}_{p['name']}"
            dot = "●" if p["mounted"] else "○"
            title = f"{dot} {p['label']}" if p["label"] else f"{dot} ({p['fstype']})"
            p_entry = {
                "id": f"↳ {p['name']}",
                "vendor": p["fstype"],
                "model": title,
                "rev": "",
                "type": self.tr("Partition", "Partition"),
                "ptype": dev_dict.get("ptype", 0),
                "dev": f"{p['dev']} ({human_size(p['size'])})",
                "blk_dev": p["dev"],
                "whole_dev": dev_dict["whole_dev"],
                "sg_dev": dev_dict["sg_dev"],
                "size_bytes": p["size"],
                "hctl": p["mountpoint"] or self.tr("Nicht gemountet", "Not mounted"),
                "ro": dev_dict.get("ro", False),
                "is_partition": True,
                "mounted": p["mounted"],
                "mountpoint": p["mountpoint"],
                "label": p["label"],
                "present": True,
            }
            self.item_lookup[piid] = p_entry
            self.tree.insert(parent_iid, tk.END, iid=piid, values=(
                p_entry["id"], p_entry["vendor"], p_entry["model"],
                "", p_entry["type"], p_entry["dev"]
            ))

    def selected_device(self):
        sel = self.tree.selection()
        if sel and sel[0] in self.item_lookup:
            return self.item_lookup[sel[0]]
        for iid, d in self.item_lookup.items():
            if not d.get("is_partition") and d.get("present"):
                return d
        return None

    def show_inspector(self):
        d = self.selected_device()
        if not d:
            return
        ro_txt = self.tr("Nein (Schreibgeschützt)", "No (Read-Only)") if d.get("ro") else self.tr("Ja (Beschreibbar)", "Yes (Writable)")
        info = (
            f"{self.tr('Hersteller / Inhalt', 'Vendor / Content')}: {d['vendor']}\n"
            f"{self.tr('Modell / Volume', 'Model / Volume')}: {d['model']}\n"
            f"{self.tr('Revision', 'Revision')}: {d['rev'] or '—'}\n"
            f"{self.tr('Typ', 'Type')}: {d['type']}\n"
            f"HCTL / Mount: {d['hctl']}\n"
            f"Block / SG: {d['blk_dev'] or '—'} / {d['sg_dev'] or '—'}\n"
            f"{self.tr('Beschreibbar', 'Writable')}: {ro_txt}\n"
            f"{self.tr('Kapazität', 'Capacity')}: {human_size(d['size_bytes'])} ({d['size_bytes']} Bytes)"
        )
        smart_txt = query_scsi_smart(d.get("sg_dev"), self.is_german)
        messagebox.showinfo(f"{d['vendor']} {d['model']} ({d['id']})", info + smart_txt)

    def mount_image_loop(self):
        path = filedialog.askopenfilename(
            title=self.tr("BlueSCSI / ZuluSCSI .hda oder .img Image öffnen", "Open BlueSCSI / ZuluSCSI .hda or .img Image"),
            filetypes=[("SCSI Disk Images", "*.hda *.img *.iso"), ("All Files", "*.*")]
        )
        if not path:
            return
        res = subprocess.run(["losetup", "--find", "--show", "--partscan", path], capture_output=True, text=True)
        if res.returncode == 0:
            loop_dev = res.stdout.strip()
            self.scan_buses(trigger_host_scan=False, quiet=True)
            self.ctrl_var.set("USB / FireWire / BlueSCSI .hda Images")
            self.reload_tree()
            self.status_var.set(self.tr(f"Image eingebunden als {loop_dev}.", f"Image attached as {loop_dev}."))
        else:
            self.status_var.set(f"losetup: {res.stderr.strip()}")

    def _unmount_all_parts(self, whole_dev):
        if not whole_dev:
            return
        for p in get_lsblk_partitions(os.path.basename(whole_dev)):
            if p["mounted"]:
                subprocess.run(["umount", "-f", p["dev"]], capture_output=True)
                if p["mountpoint"].startswith("/media/") or p["mountpoint"].startswith("/mnt/"):
                    try:
                        os.rmdir(p["mountpoint"])
                    except Exception:
                        pass
        subprocess.run(["umount", "-f", whole_dev], capture_output=True)

    def reset_and_scan(self):
        self.set_controls_busy(True)
        self.status_var.set(self.tr("Melde Volumes ab & resette SCSI-Bus...", "Unmounting volumes & resetting SCSI bus..."))

        def worker():
            cinfo = self.controllers.get(self.ctrl_var.get())
            if cinfo:
                for d in cinfo["targets"].values():
                    if d.get("whole_dev"):
                        self._unmount_all_parts(d["whole_dev"])
                    if d.get("sg_dev") and d.get("ptype", 0) == 0:
                        try:
                            sg_io_command(d["sg_dev"], [0x1B, 0x00, 0x00, 0x00, 0x01, 0x00], timeout_ms=25000)
                        except Exception:
                            pass
                    if d.get("whole_dev"):
                        subprocess.run(["blockdev", "--rereadpt", d["whole_dev"]], capture_output=True)
                if cinfo.get("parallel") and cinfo.get("host", -1) >= 0:
                    for d in list(cinfo["targets"].values()):
                        hctl = d.get("hctl", "")
                        del_path = f"/sys/class/scsi_device/{hctl}/device/delete"
                        if hctl and os.path.exists(del_path):
                            try:
                                with open(del_path, "w") as f:
                                    f.write("1")
                            except Exception:
                                pass
                    time.sleep(0.3)
                    try:
                        with open(f"/sys/class/scsi_host/host{cinfo['host']}/scan", "w") as f:
                            f.write("- - -")
                    except Exception:
                        pass
            subprocess.run(["udevadm", "settle", "--timeout=3"], capture_output=True)
            time.sleep(0.5)
            self.root.after(0, lambda: (
                self.set_controls_busy(False),
                self.scan_buses(trigger_host_scan=True, quiet=True),
                self.status_var.set(self.tr("Reset & Scan abgeschlossen.", "Reset & scan completed."))
            ))

        threading.Thread(target=worker, daemon=True).start()

    def _mount_single_partition(self, p_dev, label_hint=""):
        sudo_user = os.environ.get("SUDO_USER") or os.environ.get("USER") or "root"
        base_dir = f"/media/{sudo_user}" if os.path.isdir(f"/media/{sudo_user}") else "/mnt"
        folder = label_hint.strip().replace("/", "_") if label_hint.strip() else os.path.basename(p_dev)
        mp = os.path.join(base_dir, folder)
        os.makedirs(mp, exist_ok=True)
        res = subprocess.run(["mount", p_dev, mp], capture_output=True, text=True)
        if res.returncode != 0:
            try:
                os.rmdir(mp)
            except Exception:
                pass
            return False, res.stderr.strip()
        return True, mp

    def mount_volumes(self):
        d = self.selected_device()
        if not d or not d["blk_dev"]:
            self.status_var.set(self.tr("Bitte Laufwerk oder Partition auswählen.", "Please select a drive or partition."))
            return
        if d.get("sg_dev") and d.get("ptype", 0) == 0:
            try:
                sg_io_command(d["sg_dev"], [0x1B, 0x00, 0x00, 0x00, 0x01, 0x00], timeout_ms=25000)
                if d.get("whole_dev"):
                    subprocess.run(["blockdev", "--rereadpt", d["whole_dev"]], capture_output=True)
                    subprocess.run(["udevadm", "settle", "--timeout=2"], capture_output=True)
            except Exception:
                pass

        if d.get("is_partition"):
            ok, info = self._mount_single_partition(d["blk_dev"], d.get("label", ""))
            self.scan_buses(trigger_host_scan=False, quiet=True)
            self.status_var.set(f"{d['blk_dev']} -> {info}" if ok else f"Mount: {info}")
            return

        parts = get_lsblk_partitions(os.path.basename(d["whole_dev"]))
        if not parts:
            ok, info = self._mount_single_partition(d["whole_dev"], "")
            self.scan_buses(trigger_host_scan=False, quiet=True)
            self.status_var.set(f"{d['whole_dev']} -> {info}" if ok else f"Mount: {info}")
            return

        mounted_cnt = 0
        last_err = ""
        for p in parts:
            if p["mounted"]:
                mounted_cnt += 1
                continue
            ok, info = self._mount_single_partition(p["dev"], p["label"] or p["name"])
            if ok:
                mounted_cnt += 1
            else:
                last_err = info
        self.scan_buses(trigger_host_scan=False, quiet=True)
        if mounted_cnt > 0:
            self.status_var.set(self.tr(f"{mounted_cnt} Partition(en) von {d['whole_dev']} gemountet.",
                                        f"Mounted {mounted_cnt} partition(s) of {d['whole_dev']}."))
        else:
            self.status_var.set(f"Mount: {last_err}")

    def unmount_selected(self):
        d = self.selected_device()
        if not d or not d["blk_dev"]:
            self.status_var.set(self.tr("Bitte Laufwerk oder Partition auswählen.", "Please select a drive or partition."))
            return

        if d.get("is_partition"):
            res = subprocess.run(["umount", "-f", d["blk_dev"]], capture_output=True, text=True)
            mp = d.get("mountpoint", "")
            if res.returncode == 0 and (mp.startswith("/media/") or mp.startswith("/mnt/")):
                try:
                    os.rmdir(mp)
                except Exception:
                    pass
            self.scan_buses(trigger_host_scan=False, quiet=True)
            self.status_var.set(self.tr(f"{d['blk_dev']} abgemeldet.", f"{d['blk_dev']} unmounted.") if res.returncode == 0 else res.stderr.strip())
            return

        self._unmount_all_parts(d["whole_dev"])
        if d["whole_dev"].startswith("/dev/loop"):
            subprocess.run(["losetup", "-d", d["whole_dev"]], capture_output=True)
        self.scan_buses(trigger_host_scan=False, quiet=True)
        self.status_var.set(self.tr(f"{d['whole_dev']} abgemeldet (bereit zum Ausschalten).",
                                    f"{d['whole_dev']} unmounted (safe to power off)."))

    def eject_selected(self):
        d = self.selected_device()
        if not d or not d.get("sg_dev"):
            self.status_var.set(self.tr("Bitte Laufwerk auswählen.", "Please select a drive."))
            return
        whole = d.get("whole_dev") or d["blk_dev"]
        self._unmount_all_parts(whole)
        is_removable = d.get("ptype", 0) in (1, 5, 7)
        try:
            loej = 0x02 if is_removable else 0x00
            sg_io_command(d["sg_dev"], [0x1B, 0x00, 0x00, 0x00, loej, 0x00], timeout_ms=20000)
            if is_removable and whole:
                subprocess.run(["eject", whole], capture_output=True)
            self.scan_buses(trigger_host_scan=False, quiet=True)
            self.status_var.set(self.tr(f"{whole} abgemeldet & Spindel gestoppt (Spin-Down / Eject OK).",
                                        f"{whole} unmounted & spun down (Spin-Down / Eject OK)."))
        except Exception as ex:
            self.status_var.set(f"Eject / Spin-Down: {ex}")

    def _run_mkfs_on_target(self, fs, vol, target_dev):
        tool = f"mkfs.{fs}"
        if not shutil.which(tool):
            return False, self.tr(f"Tool '{tool}' nicht installiert.", f"Tool '{tool}' not installed.")
        if fs in ("xfs", "btrfs", "reiserfs"):
            cmd = [tool, "-f", "-L", vol, target_dev]
        elif fs == "vfat":
            cmd = [tool, "-F", "32", "-n", vol[:11], target_dev]
        elif fs == "exfat":
            cmd = [tool, "-n", vol, target_dev]
        elif fs == "hfsplus":
            cmd = [tool, "-v", vol, target_dev]
        else:
            cmd = [tool, "-F", "-L", vol, target_dev]
        res = subprocess.run(cmd, capture_output=True, text=True)
        return (res.returncode == 0), (res.stderr.strip() or res.stdout.strip())

    def partition_selected(self):
        d = self.selected_device()
        if not d or not d.get("whole_dev"):
            self.status_var.set(self.tr("Bitte Festplatte auswählen.", "Please select a disk drive."))
            return
        whole = d["whole_dev"]

        dlg = tk.Toplevel(self.root)
        dlg.title(self.tr(f"Partitionieren: {whole}", f"Partition: {whole}"))
        dlg.geometry("390x255")
        dlg.transient(self.root)
        dlg.grab_set()

        ttk.Label(dlg, text=self.tr("Partitionsschema:", "Partition Scheme:")).pack(pady=(10, 2))
        scheme_cb = ttk.Combobox(dlg, state="readonly", width=36, values=[
            "msdos — MBR (DOS / Windows / Linux)",
            "gpt — GUID Partition Table (Modern)"
        ])
        scheme_cb.current(0)
        scheme_cb.pack()

        ttk.Label(dlg, text=self.tr("Anzahl Partitionen:", "Partition Count:")).pack(pady=(8, 2))
        cnt_cb = ttk.Combobox(dlg, state="readonly", width=36, values=[
            self.tr("1 Partition (100 %)", "1 Partition (100 %)"),
            self.tr("2 Partitionen (50 % / 50 %)", "2 Partitions (50 % / 50 %)"),
            self.tr("3 Partitionen (34 % / 33 % / 33 %)", "3 Partitions (34 % / 33 % / 33 %)")
        ])
        cnt_cb.current(0)
        cnt_cb.pack()

        ttk.Label(dlg, text=self.tr("Dateisystem:", "Filesystem:")).pack(pady=(8, 2))
        fs_cb = ttk.Combobox(dlg, state="readonly", width=36, values=["ext4", "ext3", "ext2", "xfs", "btrfs", "reiserfs", "hfsplus", "vfat", "exfat"])
        fs_cb.set("ext4")
        fs_cb.pack()

        ttk.Label(dlg, text=self.tr("Volume-Name:", "Volume Label:")).pack(pady=(8, 2))
        lbl_entry = ttk.Entry(dlg, width=38)
        lbl_entry.insert(0, "SCSI_VOL")
        lbl_entry.pack()

        def do_part():
            scheme = "gpt" if scheme_cb.current() == 1 else "msdos"
            cnt = cnt_cb.current() + 1
            fs = fs_cb.get()
            base = lbl_entry.get().strip() or "SCSI_VOL"
            dlg.destroy()

            self.set_controls_busy(True)
            self.status_var.set(self.tr(f"Partitioniere {whole} ({scheme})...", f"Partitioning {whole} ({scheme})..."))

            def worker():
                self._unmount_all_parts(whole)
                if cnt == 1:
                    pcmd = ["parted", "-s", whole, "mklabel", scheme, "mkpart", "primary", "1MiB", "100%"]
                elif cnt == 2:
                    pcmd = ["parted", "-s", whole, "mklabel", scheme,
                            "mkpart", "primary", "1MiB", "50%",
                            "mkpart", "primary", "50%", "100%"]
                else:
                    pcmd = ["parted", "-s", whole, "mklabel", scheme,
                            "mkpart", "primary", "1MiB", "34%",
                            "mkpart", "primary", "34%", "67%",
                            "mkpart", "primary", "67%", "100%"]
                res = subprocess.run(pcmd, capture_output=True, text=True)
                if res.returncode != 0:
                    self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(res.stderr.strip())))
                    return

                subprocess.run(["partprobe", whole], capture_output=True)
                time.sleep(0.8)
                parts = get_lsblk_partitions(os.path.basename(whole))
                err_msg = ""
                for idx, p in enumerate(parts):
                    vname = base if cnt == 1 else f"{base}_{idx + 1}"
                    ok, msg = self._run_mkfs_on_target(fs, vname, p["dev"])
                    if not ok:
                        err_msg = msg
                self.root.after(0, lambda: (
                    self.set_controls_busy(False),
                    self.scan_buses(trigger_host_scan=False, quiet=True),
                    self.status_var.set(err_msg if err_msg else self.tr("Partitionierung abgeschlossen.", "Partitioning completed."))
                ))

            threading.Thread(target=worker, daemon=True).start()

        ttk.Button(dlg, text=self.tr("Partitionieren", "Partition"), command=do_part).pack(pady=12)

    def format_selected(self):
        d = self.selected_device()
        if not d or not d.get("blk_dev"):
            self.status_var.set(self.tr("Bitte Laufwerk oder Partition auswählen.", "Please select a drive or partition."))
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

            self.set_controls_busy(True)
            self.status_var.set(self.tr(f"Formatiere {d['blk_dev']} ({fs})...", f"Formatting {d['blk_dev']} ({fs})..."))

            def worker():
                if d.get("is_partition"):
                    subprocess.run(["umount", "-f", d["blk_dev"]], capture_output=True)
                    target = d["blk_dev"]
                else:
                    self._unmount_all_parts(d["whole_dev"])
                    parts = get_lsblk_partitions(os.path.basename(d["whole_dev"]))
                    target = parts[0]["dev"] if parts else d["whole_dev"]
                ok, msg = self._run_mkfs_on_target(fs, vol, target)
                self.root.after(0, lambda: (
                    self.set_controls_busy(False),
                    self.scan_buses(trigger_host_scan=False, quiet=True),
                    self.status_var.set(self.tr(f"{fs.upper()} auf {target} erstellt.", f"Created {fs.upper()} on {target}.") if ok else msg)
                ))

            threading.Thread(target=worker, daemon=True).start()

        ttk.Button(dlg, text=self.tr("Formatieren", "Format"), command=do_fmt).pack(pady=12)

    def low_level_format(self):
        d = self.selected_device()
        if not d:
            self.status_var.set(self.tr("Bitte Laufwerk auswählen.", "Please select a drive."))
            return

        dlg = tk.Toplevel(self.root)
        dlg.title(f"LOW-LEVEL FORMAT: {d['model']}")
        dlg.geometry("460x225")
        dlg.transient(self.root)
        dlg.grab_set()

        ttk.Label(dlg, text=self.tr(
            "ACHTUNG: Alle Sektoren werden unwiderruflich gelöscht!\nModus wählen:",
            "WARNING: All sectors will be permanently erased!\nSelect mode:"
        )).pack(pady=(12, 6), padx=12)

        mode_var = tk.IntVar(value=0)
        ttk.Radiobutton(dlg, text=self.tr("Zero-Fill (Komplett mit 0x00 überschreiben)", "Zero-Fill (Overwrite all sectors with 0x00)"), variable=mode_var, value=0).pack(anchor=tk.W, padx=20)
        ttk.Radiobutton(dlg, text=self.tr("Hardware SCSI FORMAT UNIT (CDB 0x04 — ca. 1–2 Min./GB, kein Abbruch)", "Hardware SCSI FORMAT UNIT (CDB 0x04 — ~1–2 min/GB, non-abortable)"), variable=mode_var, value=1).pack(anchor=tk.W, padx=20)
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

    def _notify_job_done(self, job_name, dev_info, result_txt, elapsed_s):
        cfg = load_mail_cfg()
        if not cfg.get("enabled") or not (cfg.get("to") or "").strip():
            return
        subj = f"[SCSI-Hasi] {job_name}: {dev_info}"
        body = (
            f"SCSI-Hasi Report ({os.uname().nodename})\n"
            f"========================================\n"
            f"Aufgabe / Task : {job_name}\n"
            f"Gerät / Device : {dev_info}\n"
            f"Dauer / Time   : {int(elapsed_s)} s ({elapsed_s/60.0:.1f} min)\n"
            f"Ergebnis       : {result_txt}\n"
        )
        threading.Thread(target=send_report_email, args=(cfg, subj, body), daemon=True).start()

    def _run_zero_fill(self, d):
        whole = d.get("whole_dev") or d.get("blk_dev")
        if not whole:
            self.status_var.set(self.tr("Kein Blockgerät.", "No block device."))
            return
        self._unmount_all_parts(whole)
        total = d["size_bytes"]
        self.set_controls_busy(True, cancellable=True)
        self.status_var.set(f"Zero-Fill (0x00) auf {whole} — 0%...")

        def worker():
            t_start = time.perf_counter()
            try:
                fd = os.open(whole, os.O_WRONLY)
                z = b"\x00" * 1048576
                done = 0
                last_pct = -1
                while True:
                    if self.cancel_flag:
                        break
                    try:
                        n = os.write(fd, z)
                        if n <= 0:
                            break
                        done += n
                        if done % 16777216 == 0:
                            os.fdatasync(fd)
                        pct = min(100, int((done * 100) / total)) if total > 0 else 0
                        if pct != last_pct:
                            last_pct = pct
                            self.root.after(0, lambda p=pct, dn=done: self.status_var.set(
                                f"Zero-Fill (0x00) — {p}% ({dn // 1000000} / {total // 1000000} MB)"
                            ))
                    except OSError:
                        break
                os.fsync(fd)
                os.close(fd)
                subprocess.run(["partprobe", whole], capture_output=True)
                dt_job = time.perf_counter() - t_start
                fin_msg = self.tr("Zero-Fill abgebrochen.", "Zero-Fill aborted.") if self.cancel_flag else self.tr("Low-Level Zero-Fill abgeschlossen (100%).", "Low-Level Zero-Fill completed (100%).")
                if not self.cancel_flag:
                    self._notify_job_done("Zero-Fill (0x00)", f"{d['vendor']} {d['model']} ({whole})", fin_msg, dt_job)
                self.root.after(0, lambda: (
                    self.set_controls_busy(False),
                    self.scan_buses(trigger_host_scan=False, quiet=True),
                    self.status_var.set(fin_msg)
                ))
            except Exception as ex:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Zero-Fill: {ex}")))

        threading.Thread(target=worker, daemon=True).start()

    def _run_scsi_format_unit(self, d):
        if not d.get("sg_dev"):
            self.status_var.set(self.tr("Kein SG-Gerät.", "No SG device."))
            return
        whole = d.get("whole_dev") or d.get("blk_dev")
        self._unmount_all_parts(whole)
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
                    self.tr(f"[{c}] SCSI FORMAT UNIT (0x04): Formatiert intern (ca. 1–2 Min./GB · Abbruch wg. Disk-FW nicht möglich)... ({s}s)",
                            f"[{c}] SCSI FORMAT UNIT (0x04): Drive formatting internally (~1–2 min/GB · abort disabled by FW)... ({s}s)")
                ))
                time.sleep(0.4)

        def worker():
            t_start = time.perf_counter()
            try:
                st, sense, _ = sg_io_command(d["sg_dev"], [0x04, 0x00, 0x00, 0x00, 0x00, 0x00], timeout_ms=7200000)
                running[0] = False
                dt_job = time.perf_counter() - t_start
                if st == 0:
                    if whole:
                        subprocess.run(["partprobe", whole], capture_output=True)
                    msg = self.tr("SCSI FORMAT UNIT (0x04): 100% — erfolgreich beendet.", "SCSI FORMAT UNIT (0x04): 100% — finished successfully.")
                else:
                    sk = sense[2] & 0x0F if len(sense) > 2 else 0
                    asc = sense[12] if len(sense) > 12 else 0
                    msg = f"SCSI FORMAT UNIT: status=0x{st:02x} senseKey=0x{sk:x} ASC=0x{asc:02x}"
                self._notify_job_done("SCSI FORMAT UNIT (0x04)", f"{d['vendor']} {d['model']} ({d['sg_dev']})", msg, dt_job)
                self.root.after(0, lambda: (
                    self.set_controls_busy(False),
                    self.scan_buses(trigger_host_scan=False, quiet=True),
                    self.status_var.set(msg)
                ))
            except Exception as ex:
                running[0] = False
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"SCSI FORMAT UNIT: {ex}")))

        threading.Thread(target=spinner, daemon=True).start()
        threading.Thread(target=worker, daemon=True).start()

    def _clear_swp(self, d):
        if not d.get("sg_dev"):
            return
        try:
            param = bytes([0x00, 0x00, 0x00, 0x00, 0x0A, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00])
            st, sense, _ = sg_io_command(d["sg_dev"], [0x15, 0x11, 0x00, 0x00, len(param), 0x00], SG_DXFER_TO_DEV, write_data=param, timeout_ms=15000)
            if st == 0:
                if d.get("whole_dev"):
                    subprocess.run(["blockdev", "--setrw", d["whole_dev"]], capture_output=True)
                    subprocess.run(["blockdev", "--rereadpt", d["whole_dev"]], capture_output=True)
                self.scan_buses(trigger_host_scan=False, quiet=True)
                self.status_var.set(self.tr("Write-Protect (SWP=0) erfolgreich aufgehoben.", "Write-Protect (SWP=0) cleared successfully."))
            else:
                sk = sense[2] & 0x0F if len(sense) > 2 else 0
                asc = sense[12] if len(sense) > 12 else 0
                self.status_var.set(f"MODE SELECT: status=0x{st:02x} senseKey=0x{sk:X} ASC=0x{asc:02X}")
        except Exception as ex:
            self.status_var.set(f"MODE SELECT: {ex}")

    def backup_image(self):
        d = self.selected_device()
        if not d or not d.get("blk_dev"):
            self.status_var.set(self.tr("Bitte Laufwerk oder Partition auswählen.", "Please select a drive or partition."))
            return
        target = d["blk_dev"]

        dlg = tk.Toplevel(self.root)
        dlg.title(self.tr(f"Backup .img: {target}", f"Backup .img: {target}"))
        dlg.geometry("440x195")
        dlg.transient(self.root)
        dlg.grab_set()

        ttk.Label(dlg, text=self.tr("Backup-Modus wählen:", "Select backup mode:")).pack(anchor=tk.W, padx=14, pady=(12, 6))
        mode_var = tk.IntVar(value=0)
        ttk.Radiobutton(dlg, text=self.tr("Standard 1:1 (Schnell, 1-MB-Blöcke)", "Standard 1:1 (Fast, 1 MB blocks)"), variable=mode_var, value=0).pack(anchor=tk.W, padx=20, pady=2)
        ttk.Radiobutton(dlg, text=self.tr("Rescue-Modus (Vorwärts + Rückwärts bei defekten Sektoren)", "Rescue Mode (Forward + Reverse on bad sectors)"), variable=mode_var, value=1).pack(anchor=tk.W, padx=20, pady=2)

        def choose_file():
            rescue = (mode_var.get() == 1)
            dlg.destroy()
            out_path = filedialog.asksaveasfilename(
                defaultextension=".img",
                initialfile=f"{d['vendor']}_{os.path.basename(target)}.img",
                filetypes=[("Raw Image (.img)", "*.img"), ("BlueSCSI Image (.hda)", "*.hda"), ("All Files", "*.*")]
            )
            if out_path:
                self._run_backup_worker(d, target, out_path, rescue)

        ttk.Button(dlg, text=self.tr("Zieldatei wählen & starten...", "Choose destination & start..."), command=choose_file).pack(pady=14)

    def _run_backup_worker(self, d, target, out_path, rescue):
        total = d["size_bytes"]
        self.set_controls_busy(True, cancellable=True)
        self.status_var.set(self.tr(
            f"Starte {'Rescue-' if rescue else ''}Backup von {target}...",
            f"Starting {'Rescue ' if rescue else ''}backup of {target}..."
        ))

        def worker():
            t_start = time.perf_counter()
            bad_blocks = 0
            try:
                fi = os.open(target, os.O_RDONLY)
                fo = os.open(out_path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)
                if not rescue or total <= 0:
                    done = 0
                    last_pct = -1
                    while True:
                        if self.cancel_flag:
                            break
                        buf = os.read(fi, 1048576)
                        if not buf:
                            break
                        os.write(fo, buf)
                        done += len(buf)
                        pct = min(100, int((done * 100) / total)) if total > 0 else 0
                        if pct != last_pct:
                            last_pct = pct
                            self.root.after(0, lambda p=pct, dn=done: self.status_var.set(f"Backup .img — {p}% ({dn // 1000000} / {total // 1000000} MB)"))
                else:
                    os.ftruncate(fo, total)
                    fwd_pos = 0
                    rev_pos = total
                    rescued = 0
                    last_pct = -1
                    step_big = 65536
                    step_sec = 512

                    while fwd_pos < rev_pos and not self.cancel_flag:
                        chunk = min(step_big, rev_pos - fwd_pos)
                        try:
                            data = os.pread(fi, chunk, fwd_pos)
                            if not data:
                                break
                            os.pwrite(fo, data, fwd_pos)
                            fwd_pos += len(data)
                            rescued += len(data)
                        except OSError:
                            stuck = False
                            while fwd_pos < rev_pos and not self.cancel_flag:
                                s_len = min(step_sec, rev_pos - fwd_pos)
                                try:
                                    sdata = os.pread(fi, s_len, fwd_pos)
                                    if not sdata:
                                        stuck = True
                                        break
                                    os.pwrite(fo, sdata, fwd_pos)
                                    fwd_pos += len(sdata)
                                    rescued += len(sdata)
                                except OSError:
                                    bad_blocks += 1
                                    stuck = True
                                    break
                            if stuck:
                                break
                        pct = min(100, int((rescued * 100) / total))
                        if pct != last_pct:
                            last_pct = pct
                            self.root.after(0, lambda p=pct, bb=bad_blocks: self.status_var.set(
                                f"Rescue Vorwärts — {p}% (Bad Blocks: {bb})"
                            ))

                    while rev_pos > fwd_pos and not self.cancel_flag:
                        chunk = min(step_big, rev_pos - fwd_pos)
                        off = rev_pos - chunk
                        try:
                            data = os.pread(fi, chunk, off)
                            if not data:
                                break
                            os.pwrite(fo, data, off)
                            rev_pos = off
                            rescued += len(data)
                        except OSError:
                            while rev_pos > fwd_pos and not self.cancel_flag:
                                s_len = min(step_sec, rev_pos - fwd_pos)
                                off = rev_pos - s_len
                                try:
                                    sdata = os.pread(fi, s_len, off)
                                    if not sdata:
                                        rev_pos = off
                                        break
                                    os.pwrite(fo, sdata, off)
                                    rev_pos = off
                                    rescued += len(sdata)
                                except OSError:
                                    bad_blocks += 1
                                    rev_pos = off
                        pct = min(100, int((rescued * 100) / total))
                        if pct != last_pct:
                            last_pct = pct
                            self.root.after(0, lambda p=pct, bb=bad_blocks: self.status_var.set(
                                f"Rescue Rückwärts — {p}% (Bad Blocks: {bb})"
                            ))

                os.close(fi)
                os.close(fo)
                dt_job = time.perf_counter() - t_start
                if self.cancel_flag:
                    fin_msg = self.tr("Backup abgebrochen.", "Backup aborted.")
                elif rescue:
                    fin_msg = self.tr(
                        f"Rescue-Backup abgeschlossen (100% · Bad Blocks übersprungen: {bad_blocks}).",
                        f"Rescue backup completed (100% · Bad blocks skipped: {bad_blocks})."
                    )
                else:
                    fin_msg = self.tr("Image-Backup abgeschlossen (100%).", "Image backup completed (100%).")
                if not self.cancel_flag:
                    self._notify_job_done("Backup .img", f"{d['vendor']} {d['model']} ({target})", fin_msg, dt_job)
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(fin_msg)))
            except Exception as ex:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Backup: {ex}")))

        threading.Thread(target=worker, daemon=True).start()

    def restore_image(self):
        d = self.selected_device()
        if not d or not d.get("whole_dev"):
            self.status_var.set(self.tr("Bitte Ziellaufwerk auswählen.", "Please select target drive."))
            return
        whole = d["whole_dev"]
        in_path = filedialog.askopenfilename(filetypes=[("SCSI Raw Images", "*.img *.hda *.iso"), ("All Files", "*.*")])
        if not in_path:
            return
        if not messagebox.askyesno("1:1 Restore", self.tr(f"WARNUNG: Alle Daten auf {whole} werden überschrieben! Fortfahren?", f"WARNING: All data on {whole} will be overwritten! Continue?")):
            return
        self._unmount_all_parts(whole)
        total = os.path.getsize(in_path)
        self.set_controls_busy(True, cancellable=True)

        def worker():
            t_start = time.perf_counter()
            try:
                fi = os.open(in_path, os.O_RDONLY)
                fo = os.open(whole, os.O_WRONLY)
                done = 0
                last_pct = -1
                while True:
                    if self.cancel_flag:
                        break
                    buf = os.read(fi, 1048576)
                    if not buf:
                        break
                    os.write(fo, buf)
                    done += len(buf)
                    if done % 16777216 == 0:
                        os.fdatasync(fo)
                    pct = min(100, int((done * 100) / total)) if total > 0 else 100
                    if pct != last_pct:
                        last_pct = pct
                        self.root.after(0, lambda p=pct, dn=done: self.status_var.set(f"Restore .img/.hda — {p}% ({dn // 1000000} / {total // 1000000} MB)"))
                os.close(fi)
                os.fsync(fo)
                os.close(fo)
                subprocess.run(["partprobe", whole], capture_output=True)
                dt_job = time.perf_counter() - t_start
                fin_msg = self.tr("Restore abgebrochen.", "Restore aborted.") if self.cancel_flag else self.tr("1:1 Restore abgeschlossen (100%).", "1:1 Restore completed (100%).")
                if not self.cancel_flag:
                    self._notify_job_done("Restore .img/.hda", f"{d['vendor']} {d['model']} ({whole})", fin_msg, dt_job)
                self.root.after(0, lambda: (
                    self.set_controls_busy(False),
                    self.scan_buses(trigger_host_scan=False, quiet=True),
                    self.status_var.set(fin_msg)
                ))
            except Exception as ex:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Restore: {ex}")))

        threading.Thread(target=worker, daemon=True).start()

    def speed_test(self):
        d = self.selected_device()
        if not d or not d.get("whole_dev"):
            self.status_var.set(self.tr("Bitte Blockgerät auswählen.", "Please select a block device."))
            return
        whole = d["whole_dev"]
        self.set_controls_busy(True)
        self.status_var.set(self.tr(f"Messe Raw-Lesegeschwindigkeit auf {whole}...", f"Measuring raw read speed on {whole}..."))

        def worker():
            try:
                subprocess.run(["blockdev", "--flushbufs", whole], capture_output=True)
                fd = os.open(whole, os.O_RDONLY)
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
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Speed {whole}: {mb_s:.2f} MB/s ({mib_s:.2f} MiB/s) — [{bus}]")))
            except Exception as ex:
                self.root.after(0, lambda: (self.set_controls_busy(False), self.status_var.set(f"Speed-Test: {ex}")))

        threading.Thread(target=worker, daemon=True).start()

    def show_settings_window(self):
        cfg = load_mail_cfg()
        dlg = tk.Toplevel(self.root)
        dlg.title(self.tr("E-Mail Report Einstellungen", "Email Report Settings"))
        dlg.transient(self.root)
        dlg.grab_set()

        en_var = tk.BooleanVar(value=bool(cfg.get("enabled")))
        ttk.Checkbutton(dlg, text=self.tr(
            "E-Mail-Report bei Abschluss (LL-Format / Backup / Restore) senden",
            "Send email report on completion (LL-Format / Backup / Restore)"
        ), variable=en_var).pack(anchor=tk.W, padx=14, pady=(12, 6))

        top_frm = ttk.Frame(dlg, padding=(14, 2))
        top_frm.pack(fill=tk.X)
        ttk.Label(top_frm, text=self.tr("Empfänger-Adresse:", "Recipient Email:"), width=19).grid(row=0, column=0, sticky=tk.W, pady=4)
        e_to = ttk.Entry(top_frm, width=32)
        e_to.insert(0, str(cfg.get("to") or ""))
        e_to.grid(row=0, column=1, sticky=tk.EW, pady=4)

        smtp_open = [bool((cfg.get("host") or "").strip())]
        smtp_frm = ttk.Frame(dlg, padding=(14, 4))

        def add_row(r, lbl, val, show=""):
            ttk.Label(smtp_frm, text=lbl, width=19).grid(row=r, column=0, sticky=tk.W, pady=3)
            e = ttk.Entry(smtp_frm, width=32, show=show)
            e.insert(0, str(val or ""))
            e.grid(row=r, column=1, sticky=tk.EW, pady=3)
            return e

        e_host = add_row(0, "SMTP Host:", cfg.get("host", ""))
        e_port = add_row(1, "SMTP Port (587/465):", cfg.get("port", 587))
        e_user = add_row(2, self.tr("SMTP Benutzer:", "SMTP User:"), cfg.get("user", ""))
        e_pass = add_row(3, self.tr("SMTP Passwort:", "SMTP Password:"), cfg.get("pass", ""), show="*")

        def autofill_smtp(_e=None):
            addr = e_to.get().strip().lower()
            presets = {
                "@web.de": ("smtp.web.de", "587"),
                "@gmx.": ("mail.gmx.net", "587"),
                "@gmail.com": ("gmail.com", "587"),
                "@googlemail.com": ("gmail.com", "587"),
                "@t-online.de": ("securesmtp.t-online.de", "587"),
                "@icloud.com": ("me.com", "587"),
                "@me.com": ("me.com", "587"),
                "@yahoo.": ("yahoo.com", "587"),
            }
            for dom, (h, pt) in presets.items():
                if dom in addr:
                    if not e_host.get().strip():
                        e_host.insert(0, h)
                    if not e_user.get().strip():
                        e_user.insert(0, e_to.get().strip())
                    e_port.delete(0, tk.END)
                    e_port.insert(0, pt)
                    break

        e_to.bind("<FocusOut>", autofill_smtp)

        toggle_btn = ttk.Button(dlg, text=self.tr(
            "▾ Eigener SMTP-Server (optional)" if smtp_open[0] else "▸ Eigener SMTP-Server (optional)",
            "▾ Custom SMTP Server (optional)" if smtp_open[0] else "▸ Custom SMTP Server (optional)"
        ))
        toggle_btn.pack(anchor=tk.W, padx=14, pady=(4, 2))

        btns = ttk.Frame(dlg, padding=(14, 10))

        def toggle_smtp():
            smtp_open[0] = not smtp_open[0]
            if smtp_open[0]:
                autofill_smtp()
                smtp_frm.pack(fill=tk.X, before=btns)
                toggle_btn.configure(text=self.tr("▾ Eigener SMTP-Server (optional)", "▾ Custom SMTP Server (optional)"))
            else:
                smtp_frm.pack_forget()
                toggle_btn.configure(text=self.tr("▸ Eigener SMTP-Server (optional)", "▸ Custom SMTP Server (optional)"))

        toggle_btn.configure(command=toggle_smtp)
        if smtp_open[0]:
            smtp_frm.pack(fill=tk.X)

        def collect():
            return {
                "enabled": en_var.get(),
                "to": e_to.get().strip(),
                "mode": "smtp" if e_host.get().strip() else "local",
                "host": e_host.get().strip(),
                "port": int(e_port.get().strip() or 587),
                "user": e_user.get().strip(),
                "pass": e_pass.get(),
            }

        def do_test():
            c = collect()
            save_mail_cfg(c)
            ok, info = send_report_email(c, "[SCSI-Hasi] Test-Report", "Test-Nachricht von SCSI-Hasi Linux.")
            messagebox.showinfo("E-Mail Test", self.tr("Test-E-Mail erfolgreich gesendet!", "Test email sent successfully!") if ok else f"Info: {info}")

        def do_save():
            save_mail_cfg(collect())
            self.status_var.set(self.tr("E-Mail-Einstellungen gespeichert.", "Email settings saved."))
            dlg.destroy()

        btns.pack(fill=tk.X)
        ttk.Button(btns, text=self.tr("Test-E-Mail senden", "Send Test Email"), command=do_test).pack(side=tk.LEFT)
        ttk.Button(btns, text=self.tr("Speichern", "Save"), command=do_save).pack(side=tk.RIGHT)

    def show_about_window(self):
        win = tk.Toplevel(self.root)
        win.title(self.tr("Über SCSI-Hasi", "About SCSI-Hasi"))
        win.geometry("420x305")
        win.transient(self.root)

        clicks = [0]
        about_img = load_bunny_icon(2)
        if about_img:
            bunny = tk.Button(win, image=about_img, relief=tk.FLAT, borderwidth=0, highlightthickness=0)
            bunny.image = about_img
        else:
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
