// SCSI-Hasi — Universal SCSI Bus Manager for Linux (GTK3 + SG_IO)
// Copyright (C) 2026 Tom Conrads & Gemini — Licensed under GNU GPL v3.0

#include <gtk/gtk.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <scsi/sg.h>
#include <linux/fs.h>

typedef struct {
    int host;
    char name[160];
    gboolean isSataOrSystem;
} ScsiHost;

typedef struct {
    int host, channel, id, lun;
    char vendor[32];
    char model[64];
    char rev[16];
    int type;
    char sgDev[32];
    char blkDev[32];
    uint64_t sizeBytes;
    gboolean isSystemLocked;
} ScsiDev;

typedef struct {
    int mode; // 0 = ZeroFill, 1 = CDB 0x04, 2 = Format, 3 = Backup
    ScsiDev dev;
    char cmd[768];
    char doneMsg[256];
} WorkerTask;

static ScsiHost g_hosts[32];
static int g_hostCount = 0;
static ScsiDev g_devs[128];
static int g_devCount = 0;
static gboolean g_en = FALSE;
static gboolean g_busy = FALSE;
static guint g_pulseTimer = 0;

static GtkWidget *g_win, *g_combo, *g_tree, *g_prog, *g_status;
static GtkWidget *g_bRescan, *g_bLang, *g_bHide, *g_bAbout, *g_bEject, *g_bSwp, *g_bFmt, *g_bLLFmt, *g_bBackup, *g_bSpeed;
static GtkTreeStore *g_store;
static GtkStatusIcon *g_tray = NULL;

static const char* tr(const char* de, const char* en) { return g_en ? en : de; }
static void set_status(const char* s) { gtk_label_set_text(GTK_LABEL(g_status), s); }
static gboolean idle_set_status_cb(gpointer data) {
    char* msg = (char*)data;
    if (GTK_IS_LABEL(g_status)) gtk_label_set_text(GTK_LABEL(g_status), msg);
    free(msg);
    return FALSE;
}
static void set_status_async(const char* msg) {
    g_idle_add(idle_set_status_cb, strdup(msg));
}


static gboolean pulse_prog(gpointer data) {
    if (!g_busy) return FALSE;
    gtk_progress_bar_pulse(GTK_PROGRESS_BAR(g_prog));
    return TRUE;
}

static void set_busy(gboolean busy) {
    g_busy = busy;
    if (busy) {
        gtk_widget_show(g_prog);
        if (!g_pulseTimer) g_pulseTimer = g_timeout_add(80, pulse_prog, NULL);
    } else {
        if (g_pulseTimer) { g_source_remove(g_pulseTimer); g_pulseTimer = 0; }
        gtk_widget_hide(g_prog);
    }
    GtkWidget* btns[] = {g_bRescan, g_bEject, g_bSwp, g_bFmt, g_bLLFmt, g_bBackup, g_bSpeed};
    for (int i = 0; i < 7; i++) gtk_widget_set_sensitive(btns[i], !busy);
}

static void read_sysfs_line(const char* path, char* out, size_t maxLen) {
    out[0] = 0;
    FILE* f = fopen(path, "r");
    if (!f) return;
    if (fgets(out, maxLen, f)) {
        size_t l = strlen(out);
        while (l > 0 && (out[l-1] == '\n' || out[l-1] == '\r' || out[l-1] == ' ')) out[--l] = 0;
    }
    fclose(f);
}

static gboolean send_sg_io(const char* sgPath, uint8_t* cdb, int cdbLen, int dir, void* buf, int bufLen, uint8_t* senseOut, int timeoutMs) {
    int fd = open(sgPath, O_RDWR | O_NONBLOCK);
    if (fd < 0) return FALSE;
    uint8_t sense[32] = {0};
    sg_io_hdr_t io = {0};
    io.interface_id = 'S';
    io.cmd_len = cdbLen;
    io.mx_sb_len = sizeof(sense);
    io.dxfer_direction = dir;
    io.dxfer_len = bufLen;
    io.dxferp = buf;
    io.cmdp = cdb;
    io.sbp = sense;
    io.timeout = timeoutMs;
    int rc = ioctl(fd, SG_IO, &io);
    if (senseOut) memcpy(senseOut, sense, 32);
    close(fd);
    return (rc == 0 && io.status == 0);
}

static void update_ui_lang(void) {
    gtk_window_set_title(GTK_WINDOW(g_win), tr("SCSI-Hasi — Universeller SCSI-Bus-Manager (Linux)",
                                                "SCSI-Hasi — Universal SCSI Bus Manager (Linux)"));
    gtk_button_set_label(GTK_BUTTON(g_bRescan), tr("Bus scannen",       "Rescan Bus"));
    gtk_button_set_label(GTK_BUTTON(g_bLang),   g_en ? "Deutsch" : "English");
    gtk_button_set_label(GTK_BUTTON(g_bHide),   tr("Ausblenden",        "Hide Window"));
    gtk_button_set_label(GTK_BUTTON(g_bAbout),  tr("Info",              "About"));
    gtk_button_set_label(GTK_BUTTON(g_bEject),  tr("Auswerfen / Stop",  "Eject / Spin-Down"));
    gtk_button_set_label(GTK_BUTTON(g_bSwp),    tr("SWP entsperren",    "SWP Unlock (0x15)"));
    gtk_button_set_label(GTK_BUTTON(g_bFmt),    tr("Formatieren...",    "Format..."));
    gtk_button_set_label(GTK_BUTTON(g_bLLFmt),  tr("LL-Format (00/04)", "LL-Format (00/04)"));
    gtk_button_set_label(GTK_BUTTON(g_bBackup), tr("1:1 Backup (.img)", "1:1 Backup (.img)"));
    gtk_button_set_label(GTK_BUTTON(g_bSpeed),  tr("Speed-Test (MB/s)", "Speed Test (MB/s)"));
}

static void scan_hosts_and_devices(void) {
    g_hostCount = 0;
    g_devCount = 0;
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(g_combo));

    DIR* dd = opendir("/sys/bus/scsi/devices");
    if (dd) {
        struct dirent* de;
        while ((de = readdir(dd)) != NULL && g_devCount < 128) {
            int h, c, id, lun;
            if (sscanf(de->d_name, "%d:%d:%d:%d", &h, &c, &id, &lun) != 4) continue;
            ScsiDev* d = &g_devs[g_devCount++];
            memset(d, 0, sizeof(ScsiDev));
            d->host = h; d->channel = c; d->id = id; d->lun = lun;

            char base[256], path[320], tmp[64];
            snprintf(base, sizeof(base), "/sys/bus/scsi/devices/%s", de->d_name);
            snprintf(path, sizeof(path), "%s/vendor", base); read_sysfs_line(path, d->vendor, sizeof(d->vendor));
            snprintf(path, sizeof(path), "%s/model", base);  read_sysfs_line(path, d->model, sizeof(d->model));
            snprintf(path, sizeof(path), "%s/rev", base);    read_sysfs_line(path, d->rev, sizeof(d->rev));
            snprintf(path, sizeof(path), "%s/type", base);   read_sysfs_line(path, tmp, sizeof(tmp));
            d->type = atoi(tmp);

            snprintf(path, sizeof(path), "%s/scsi_generic", base);
            DIR* sgDir = opendir(path);
            if (sgDir) {
                struct dirent* sge;
                while ((sge = readdir(sgDir)) != NULL) {
                    if (strncmp(sge->d_name, "sg", 2) == 0) {
                        snprintf(d->sgDev, sizeof(d->sgDev), "/dev/%s", sge->d_name);
                        break;
                    }
                }
                closedir(sgDir);
            }

            snprintf(path, sizeof(path), "%s/block", base);
            DIR* blkDir = opendir(path);
            if (blkDir) {
                struct dirent* bde;
                while ((bde = readdir(blkDir)) != NULL) {
                    if (bde->d_name[0] != '.') {
                        snprintf(d->blkDev, sizeof(d->blkDev), "/dev/%s", bde->d_name);
                        int fd = open(d->blkDev, O_RDONLY | O_NONBLOCK);
                        if (fd >= 0) {
                            ioctl(fd, BLKGETSIZE64, &d->sizeBytes);
                            close(fd);
                        }
                        if (strcmp(bde->d_name, "sda") == 0) d->isSystemLocked = TRUE;
                        break;
                    }
                }
                closedir(blkDir);
            }
        }
        closedir(dd);
    }

    DIR* dh = opendir("/sys/class/scsi_host");
    if (dh) {
        struct dirent* de;
        while ((de = readdir(dh)) != NULL && g_hostCount < 32) {
            if (strncmp(de->d_name, "host", 4) != 0) continue;
            int hnum = atoi(de->d_name + 4);
            char pProc[256], procName[128];
            snprintf(pProc, sizeof(pProc), "/sys/class/scsi_host/host%d/proc_name", hnum);
            read_sysfs_line(pProc, procName, sizeof(procName));
            if (!procName[0]) strcpy(procName, "SCSI Host");

            gboolean isSata = (strstr(procName, "ahci") || strstr(procName, "ata") || strstr(procName, "nvme"));
            gboolean hasDevs = FALSE;
            for (int k = 0; k < g_devCount; k++) {
                if (g_devs[k].host == hnum) {
                    hasDevs = TRUE;
                    if (isSata) g_devs[k].isSystemLocked = TRUE;
                }
            }
            if (isSata && !hasDevs) continue; // Hide empty SATA ports

            g_hosts[g_hostCount].host = hnum;
            g_hosts[g_hostCount].isSataOrSystem = isSata;
            snprintf(g_hosts[g_hostCount].name, sizeof(g_hosts[g_hostCount].name),
                     "Host %d — %s%s", hnum, procName, isSata ? " [SATA/Intern]" : "");
            g_hostCount++;
        }
        closedir(dh);
    }

    int defaultIdx = 0;
    for (int i = 0; i < g_hostCount; i++) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_combo), g_hosts[i].name);
        if (!g_hosts[i].isSataOrSystem && defaultIdx == 0) defaultIdx = i;
    }
    if (g_hostCount > 0) gtk_combo_box_set_active(GTK_COMBO_BOX(g_combo), defaultIdx);
}

static void refresh_tree(void) {
    gtk_tree_store_clear(g_store);
    int idx = gtk_combo_box_get_active(GTK_COMBO_BOX(g_combo));
    if (idx < 0 || idx >= g_hostCount) return;
    int selHost = g_hosts[idx].host;

    for (int i = 0; i < g_devCount; i++) {
        if (g_devs[i].host != selHost) continue;
        char idStr[24], nodeStr[128];
        snprintf(idStr, sizeof(idStr), "%d:%d", g_devs[i].id, g_devs[i].lun);
        if (g_devs[i].blkDev[0]) {
            snprintf(nodeStr, sizeof(nodeStr), "%s / %s (%.2f GB)%s",
                     g_devs[i].blkDev, g_devs[i].sgDev, (double)g_devs[i].sizeBytes / 1e9,
                     g_devs[i].isSystemLocked ? "  [SYSTEM / SATA LOCKED]" : "");
        } else {
            snprintf(nodeStr, sizeof(nodeStr), "%s (Raw SCSI Target)", g_devs[i].sgDev[0] ? g_devs[i].sgDev : "—");
        }
        GtkTreeIter iter;
        gtk_tree_store_append(g_store, &iter, NULL);
        gtk_tree_store_set(g_store, &iter, 0, idStr, 1, g_devs[i].vendor, 2, g_devs[i].model,
                           3, g_devs[i].rev, 4, nodeStr, 5, i, -1);

        if (g_devs[i].blkDev[0]) {
            const char* bname = g_devs[i].blkDev + 5;
            DIR* bd = opendir("/sys/class/block");
            if (bd) {
                struct dirent* pe;
                while ((pe = readdir(bd)) != NULL) {
                    if (strncmp(pe->d_name, bname, strlen(bname)) == 0 && strlen(pe->d_name) > strlen(bname)) {
                        char pPath[320], szTxt[64];
                        snprintf(pPath, sizeof(pPath), "/sys/class/block/%s/size", pe->d_name);
                        read_sysfs_line(pPath, szTxt, sizeof(szTxt));
                        double pGb = (atof(szTxt) * 512.0) / 1e9;
                        char pNode[96];
                        snprintf(pNode, sizeof(pNode), "/dev/%s (%.2f GB)", pe->d_name, pGb);
                        GtkTreeIter child;
                        gtk_tree_store_append(g_store, &child, &iter);
                        gtk_tree_store_set(g_store, &child, 0, "↳ Part", 1, "", 2, pe->d_name, 3, "", 4, pNode, 5, i, -1);
                    }
                }
                closedir(bd);
            }
        }
    }
    gtk_tree_view_expand_all(GTK_TREE_VIEW(g_tree));
}

static gboolean on_worker_finished(gpointer data) {
    WorkerTask* wt = (WorkerTask*)data;
    set_busy(FALSE);
    scan_hosts_and_devices();
    refresh_tree();
    set_status(wt->doneMsg);
    free(wt);
    return FALSE;
}

static gpointer worker_thread_func(gpointer data) {
    WorkerTask* wt = (WorkerTask*)data;
    if (wt->mode == 0) {
        char ucmd[128];
        snprintf(ucmd, sizeof(ucmd), "umount %s* 2>/dev/null", wt->dev.blkDev);
        int urc = system(ucmd); (void)urc;
        int fd = open(wt->dev.blkDev, O_WRONLY);
        if (fd < 0) {
            snprintf(wt->doneMsg, sizeof(wt->doneMsg), "Zero-Fill failed: cannot open %s", wt->dev.blkDev);
        } else {
            void* z = calloc(1, 1024 * 1024);
            uint64_t written = 0, total = wt->dev.sizeBytes;
            int lastPct = -1;
            while (1) {
                ssize_t w = write(fd, z, 1024 * 1024);
                if (w <= 0) break;
                written += (uint64_t)w;
                if (total > 0) {
                    int pct = (int)((written * 100) / total);
                    if (pct > 100) pct = 100;
                    if (pct != lastPct) {
                        lastPct = pct;
                        char pmsg[128];
                        snprintf(pmsg, sizeof(pmsg), "Zero-Fill (0x00): %d%% (%llu / %llu MB)...",
                                 pct, (unsigned long long)(written / 1048576ULL), (unsigned long long)(total / 1048576ULL));
                        set_status_async(pmsg);
                    }
                }
            }
            fsync(fd);
            free(z);
            close(fd);
            snprintf(wt->doneMsg, sizeof(wt->doneMsg), "Zero-Fill (0x00): 100%% (%llu MB)", (unsigned long long)(written / 1048576ULL));
        }
    } else if (wt->mode == 1) {
        uint8_t cdb[6] = {0x04, 0x02, 0, 0, 0, 0}, sense[32] = {0};
        gboolean ok = send_sg_io(wt->dev.sgDev, cdb, 6, SG_DXFER_NONE, NULL, 0, sense, 30000);
        if (ok) {
            for (int t = 0; t < 3600; t++) {
                sleep(2);
                uint8_t req[6] = {0x03, 0, 0, 0, 32, 0}, sb[32] = {0};
                send_sg_io(wt->dev.sgDev, req, 6, SG_DXFER_FROM_DEV, sb, 32, NULL, 5000);
                if ((sb[2] & 0x0F) == 0x02 && sb[12] == 0x04 && sb[13] == 0x04) {
                    int pct = ((sb[16] << 8) | sb[17]) * 100 / 65535;
                    char pmsg[128];
                    snprintf(pmsg, sizeof(pmsg), "SCSI FORMAT UNIT (0x04): %d%%...", pct);
                    set_status_async(pmsg);
                    continue;
                }
                break;
            }
        }
        snprintf(wt->doneMsg, sizeof(wt->doneMsg), "SCSI FORMAT UNIT (0x04 Immed): %s (Sense=0x%X ASC=0x%02X)",
                 ok ? "SUCCESS" : "Rejected", sense[2] & 0x0F, sense[12]);
    } else {
        int rc = system(wt->cmd);
        if (wt->mode == 0) {
            snprintf(wt->doneMsg, sizeof(wt->doneMsg), "%s",
                     rc == 0 ? tr("Zero-Fill abgeschlossen.", "Zero-Fill finished.") : "Zero-Fill failed");
        } else if (wt->mode == 2) {
            snprintf(wt->doneMsg, sizeof(wt->doneMsg), "%s",
                     rc == 0 ? tr("Formatierung abgeschlossen.", "Formatting completed.")
                             : tr("Fehler beim Formatieren (mkfs/parted prüfen).", "Format error (check mkfs/parted)."));
        } else if (wt->mode == 3) {
            snprintf(wt->doneMsg, sizeof(wt->doneMsg), "%s",
                     rc == 0 ? tr("1:1 Backup abgeschlossen.", "1:1 Backup complete.") : "Backup failed");
        }
    }
    g_idle_add(on_worker_finished, wt);
    return NULL;
}

static ScsiDev* get_selected_dev(void) {
    GtkTreeSelection* sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(g_tree));
    GtkTreeModel* model; GtkTreeIter iter;
    if (gtk_tree_selection_get_selected(sel, &model, &iter)) {
        int idx = -1;
        gtk_tree_model_get(model, &iter, 5, &idx, -1);
        if (idx >= 0 && idx < g_devCount) return &g_devs[idx];
    }
    return NULL;
}

static gboolean check_writable(ScsiDev* d, gboolean allowRaw) {
    if (!d || (!allowRaw && !d->blkDev[0])) {
        set_status(tr("Bitte zuerst ein SCSI-Laufwerk auswählen.", "Please select a SCSI drive first."));
        return FALSE;
    }
    if (d->isSystemLocked) {
        GtkWidget* md = gtk_message_dialog_new(GTK_WINDOW(g_win), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
            "%s", tr("SICHERHEITSSPERRE: Internes SATA/System-Laufwerk ist geschützt!",
                     "SAFETY LOCK: Internal SATA/System drive is protected!"));
        gtk_dialog_run(GTK_DIALOG(md));
        gtk_widget_destroy(md);
        return FALSE;
    }
    return TRUE;
}

static void on_row_activated(GtkTreeView* tv, GtkTreePath* path, GtkTreeViewColumn* col, gpointer data) {
    ScsiDev* d = get_selected_dev();
    if (!d) return;
    uint8_t ms[16] = {0}, sense[32] = {0};
    uint8_t cdb[6] = {0x1A, 0x00, 0x3F, 0x00, 16, 0x00};
    gboolean wp = FALSE;
    if (d->sgDev[0] && send_sg_io(d->sgDev, cdb, 6, SG_DXFER_FROM_DEV, ms, 16, sense, 5000)) {
        wp = (ms[2] & 0x80) != 0;
    }
    GtkWidget* md = gtk_message_dialog_new(GTK_WINDOW(g_win), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
        "Host %d | Bus %d | ID %d | LUN %d\nVendor: %s\nModel: %s\nRev: %s\nBlock: %s | Generic: %s\nWrite-Protect (WP): %s",
        d->host, d->channel, d->id, d->lun, d->vendor, d->model, d->rev,
        d->blkDev[0] ? d->blkDev : "—", d->sgDev[0] ? d->sgDev : "—",
        wp ? tr("JA (Gesperrt)", "YES (Locked)") : tr("Nein (Beschreibbar)", "No (Writable)"));
    gtk_dialog_run(GTK_DIALOG(md));
    gtk_widget_destroy(md);
}

static void on_rescan(GtkWidget* w, gpointer data) {
    for (int i = 0; i < g_hostCount; i++) {
        char p[128];
        snprintf(p, sizeof(p), "/sys/class/scsi_host/host%d/scan", g_hosts[i].host);
        FILE* f = fopen(p, "w");
        if (f) { fputs("- - -\n", f); fclose(f); }
    }
    scan_hosts_and_devices();
    refresh_tree();
    set_status(tr("SCSI-Busse neu gescannt.", "SCSI buses rescanned."));
}

static void on_eject(GtkWidget* w, gpointer data) {
    ScsiDev* d = get_selected_dev();
    if (!check_writable(d, TRUE) || !d->sgDev[0]) return;
    uint8_t cdb[6] = {0x1B, 0, 0, 0, 0x02, 0}, sense[32] = {0};
    gboolean ok = send_sg_io(d->sgDev, cdb, 6, SG_DXFER_NONE, NULL, 0, sense, 15000);
    set_status(ok ? tr("START STOP UNIT (0x1B) gesendet.", "START STOP UNIT (0x1B) sent.")
                  : tr("Auswerfen / Spin-Down abgelehnt.", "Eject / Spin-Down rejected."));
}

static void on_swp(GtkWidget* w, gpointer data) {
    ScsiDev* d = get_selected_dev();
    if (!check_writable(d, TRUE) || !d->sgDev[0]) return;
    uint8_t param[12] = {0, 0, 0, 0, 0x0A, 0x06, 0, 0, 0, 0, 0, 0};
    uint8_t cdb[6] = {0x15, 0x11, 0, 0, 12, 0}, sense[32] = {0};
    gboolean ok = send_sg_io(d->sgDev, cdb, 6, SG_DXFER_TO_DEV, param, 12, sense, 10000);
    char msg[128];
    snprintf(msg, sizeof(msg), "MODE SELECT (SWP=0): %s (Sense=0x%X ASC=0x%02X)", ok ? "OK" : "Rejected", sense[2] & 0x0F, sense[12]);
    set_status(msg);
}

static void on_format(GtkWidget* w, gpointer data) {
    ScsiDev* d = get_selected_dev();
    if (!check_writable(d, FALSE)) return;

    GtkWidget* dlg = gtk_dialog_new_with_buttons(tr("Partitionieren & Formatieren", "Partition & Format"),
        GTK_WINDOW(g_win), GTK_DIALOG_MODAL, tr("Starten", "Start"), GTK_RESPONSE_ACCEPT, tr("Abbrechen", "Cancel"), GTK_RESPONSE_CANCEL, NULL);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 380, 210);
    GtkWidget* box = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);

    GtkWidget* cbScheme = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(cbScheme), "gpt");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(cbScheme), "msdos");
    gtk_combo_box_set_active(GTK_COMBO_BOX(cbScheme), 0);

    GtkWidget* cbFs = gtk_combo_box_text_new();
    const char* fsList[] = {"ext4", "ext3", "ext2", "xfs", "btrfs", "reiserfs", "vfat", "exfat", "ntfs", "hfsplus"};
    for (int i = 0; i < 10; i++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(cbFs), fsList[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(cbFs), 0);

    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry), "SCSI_DISK");

    gtk_box_pack_start(GTK_BOX(box), cbScheme, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(box), cbFs, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 4);
    gtk_widget_show_all(dlg);

    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        const char* sch = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(cbScheme));
        const char* fs  = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(cbFs));
        const char* lbl = gtk_entry_get_text(GTK_ENTRY(entry));
        WorkerTask* wt = calloc(1, sizeof(WorkerTask));
        wt->mode = 2;
        wt->dev = *d;
        snprintf(wt->cmd, sizeof(wt->cmd),
                 "umount %s* 2>/dev/null; parted -s %s mklabel %s mkpart primary 0%% 100%% && sleep 1 && "
                 "if [ \"%s\" = \"vfat\" ]; then mkfs.vfat -F 32 -n \"%s\" %s1; "
                 "elif [ \"%s\" = \"xfs\" ] || [ \"%s\" = \"btrfs\" ] || [ \"%s\" = \"reiserfs\" ]; then mkfs.%s -f -L \"%s\" %s1; "
                 "else mkfs.%s -F -L \"%s\" %s1; fi",
                 d->blkDev, d->blkDev, sch, fs, lbl, d->blkDev, fs, fs, fs, fs, lbl, d->blkDev, fs, lbl, d->blkDev);
        set_busy(TRUE);
        set_status(tr("Partitioniere & formatiere im Hintergrund...", "Partitioning & formatting in background..."));
        g_thread_new("fmt-worker", worker_thread_func, wt);
    }
    gtk_widget_destroy(dlg);
}

static void on_llfmt(GtkWidget* w, gpointer data) {
    ScsiDev* d = get_selected_dev();
    if (!check_writable(d, FALSE)) return;
    GtkWidget* md = gtk_message_dialog_new(GTK_WINDOW(g_win), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_YES_NO,
        "%s", tr("JA = Kompletter Sektor-Zero-Fill (0x00) | NEIN = Hardware SCSI FORMAT UNIT (0x04)\n(Nutzung auf eigenes Risiko!)",
                 "YES = Full Sector Zero-Fill (0x00) | NO = Hardware SCSI FORMAT UNIT (0x04)\n(Use at your own risk!)"));
    int r = gtk_dialog_run(GTK_DIALOG(md));
    gtk_widget_destroy(md);
    if (r == GTK_RESPONSE_YES || r == GTK_RESPONSE_NO) {
        WorkerTask* wt = calloc(1, sizeof(WorkerTask));
        wt->dev = *d;
        if (r == GTK_RESPONSE_YES) {
            wt->mode = 0;
            snprintf(wt->cmd, sizeof(wt->cmd), "umount %s* 2>/dev/null; dd if=/dev/zero of=%s bs=1M status=none", d->blkDev, d->blkDev);
            set_status(tr("Schreibe Nullen (0x00) im Hintergrund...", "Zero-filling sectors (0x00) in background..."));
        } else {
            wt->mode = 1;
            set_status(tr("Sende Hardware SCSI FORMAT UNIT (0x04)...", "Executing Hardware SCSI FORMAT UNIT (0x04)..."));
        }
        set_busy(TRUE);
        g_thread_new("llfmt-worker", worker_thread_func, wt);
    }
}

static void on_backup(GtkWidget* w, gpointer data) {
    ScsiDev* d = get_selected_dev();
    if (!d || !d->blkDev[0]) return;
    GtkWidget* fc = gtk_file_chooser_dialog_new(tr("1:1 Image speichern", "Save 1:1 Image"),
        GTK_WINDOW(g_win), GTK_FILE_CHOOSER_ACTION_SAVE, tr("Abbrechen", "Cancel"), GTK_RESPONSE_CANCEL, tr("Speichern", "Save"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(fc), "SCSI_Backup.img");
    if (gtk_dialog_run(GTK_DIALOG(fc)) == GTK_RESPONSE_ACCEPT) {
        char* out = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(fc));
        WorkerTask* wt = calloc(1, sizeof(WorkerTask));
        wt->mode = 3;
        wt->dev = *d;
        snprintf(wt->cmd, sizeof(wt->cmd), "dd if=%s of=\"%s\" bs=1M status=none", d->blkDev, out);
        g_free(out);
        set_busy(TRUE);
        set_status(tr("Erstelle 1:1 Backup im Hintergrund...", "Creating 1:1 backup in background..."));
        g_thread_new("backup-worker", worker_thread_func, wt);
    }
    gtk_widget_destroy(fc);
}

static void on_speed(GtkWidget* w, gpointer data) {
    ScsiDev* d = get_selected_dev();
    if (!d || !d->blkDev[0]) return;
    int fd = open(d->blkDev, O_RDONLY);
    if (fd < 0) return;
    void* buf = malloc(1024 * 1024);
    GTimer* tm = g_timer_new();
    uint64_t total = 0;
    for (int i = 0; i < 32; i++) {
        ssize_t n = read(fd, buf, 1024 * 1024);
        if (n <= 0) break;
        total += n;
    }
    double sec = g_timer_elapsed(tm, NULL);
    g_timer_destroy(tm);
    free(buf); close(fd);
    char msg[128];
    snprintf(msg, sizeof(msg), tr("Lesegeschwindigkeit: %.2f MB/s", "Sequential Read Speed: %.2f MB/s"), (total / 1048576.0) / (sec > 0 ? sec : 0.01));
    set_status(msg);
}

static int g_eggStep = 0, g_eggRx = 20, g_eggDir = 4, g_eggGx = 540;
static GdkPixbuf* g_eggPix = NULL;

static gboolean on_egg_draw(GtkWidget* w, cairo_t* cr, gpointer data) {
    cairo_set_source_rgb(cr, 0.06, 0.08, 0.06);
    cairo_paint(cr);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 14);
    cairo_set_source_rgb(cr, 0.45, 1.0, 0.45);
    cairo_move_to(cr, 20, 28);
    cairo_show_text(cr, tr("Monty Python — Das Killerkaninchen von Caerbannog",
                           "Monty Python — Killer Rabbit of Caerbannog"));

    cairo_set_font_size(cr, 13);
    const char* line = "";
    if (g_eggStep < 45) {
        cairo_set_source_rgb(cr, 1.0, 0.9, 0.45);
        line = tr("\"Seht euch nur die Knochen an!\" — Zieht die Heilige Handgranate...",
                  "\"Look at the bones!\" — Pulling out the Holy Hand Grenade...");
    } else if (g_eggStep < 95) {
        cairo_set_source_rgb(cr, 1.0, 0.9, 0.45);
        line = tr("\"Eins... zwei... fünf!\" — \"Drei, Herr!\" — \"DREI!\"",
                  "\"One... two... five!\" — \"Three, sir!\" — \"THREE!\"");
    } else {
        cairo_set_source_rgb(cr, 1.0, 0.35, 0.35);
        line = tr("BOOOOM! \"Lauft weg! Lauft weg!\"",
                  "BOOOOM! \"Run away! Run away!\"");
    }
    cairo_move_to(cr, 20, 56);
    cairo_show_text(cr, line);

    int hop = (g_eggStep % 10 < 5) ? 0 : -12;
    if (g_eggPix) {
        gdk_cairo_set_source_pixbuf(cr, g_eggPix, g_eggRx, 110 + hop);
        cairo_paint(cr);
    }
    if (g_eggStep >= 45 && g_eggStep < 95) {
        cairo_set_source_rgb(cr, 1.0, 0.8, 0.0);
        cairo_arc(cr, g_eggGx, 134, 12, 0, 2 * G_PI);
        cairo_fill(cr);
    }
    return FALSE;
}

static gboolean on_egg_tick(gpointer data) {
    GtkWidget* ew = (GtkWidget*)data;
    if (!GTK_IS_WIDGET(ew)) return FALSE;
    g_eggStep++;
    g_eggRx += g_eggDir;
    if (g_eggRx > 220) g_eggDir = -4;
    if (g_eggRx < 20)  g_eggDir = 4;
    if (g_eggStep > 45 && g_eggGx > g_eggRx + 30) g_eggGx -= 9;
    if (g_eggStep == 95) {
        int x, y;
        gtk_window_get_position(GTK_WINDOW(ew), &x, &y);
        for (int s = 0; s < 10; s++) {
            gtk_window_move(GTK_WINDOW(ew), x + ((s % 2) ? 10 : -10), y);
            while (gtk_events_pending()) gtk_main_iteration();
            g_usleep(25000);
        }
        gtk_window_move(GTK_WINDOW(ew), x, y);
    }
    gtk_widget_queue_draw(ew);
    return TRUE;
}

static void launch_easter_egg(void) {
    g_eggStep = 0; g_eggRx = 20; g_eggDir = 4; g_eggGx = 540;
    if (!g_eggPix) {
        g_eggPix = gdk_pixbuf_new_from_file_at_size("/usr/share/pixmaps/scsi-hasi.png", 56, 56, NULL);
    }
    GtkWidget* ew = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(ew), tr("Die Heilige Handgranate von Antiochia", "Holy Hand Grenade of Antioch"));
    gtk_window_set_default_size(GTK_WINDOW(ew), 600, 220);
    gtk_window_set_transient_for(GTK_WINDOW(ew), GTK_WINDOW(g_win));
    GtkWidget* da = gtk_drawing_area_new();
    gtk_container_add(GTK_CONTAINER(ew), da);
    g_signal_connect(da, "draw", G_CALLBACK(on_egg_draw), NULL);
    guint tid = g_timeout_add(75, on_egg_tick, ew);
    g_signal_connect_swapped(ew, "destroy", G_CALLBACK(g_source_remove), GUINT_TO_POINTER(tid));
    gtk_widget_show_all(ew);
}

static int g_aboutClicks = 0;
static gboolean on_about_icon_click(GtkWidget* w, GdkEventButton* ev, gpointer dlg) {
    g_aboutClicks++;
    if (g_aboutClicks >= 3) {
        gtk_widget_destroy(GTK_WIDGET(dlg));
        launch_easter_egg();
    }
    return TRUE;
}

static void on_about(GtkWidget* w, gpointer data) {
    g_aboutClicks = 0;
    GtkWidget* dlg = gtk_dialog_new_with_buttons(tr("Über SCSI-Hasi", "About SCSI-Hasi"),
        GTK_WINDOW(g_win), GTK_DIALOG_MODAL, "OK", GTK_RESPONSE_OK, NULL);
    GtkWidget* box = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(box), 14);

    GtkWidget* hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_size("/usr/share/pixmaps/scsi-hasi.png", 64, 64, NULL);
    GtkWidget* img = pb ? gtk_image_new_from_pixbuf(pb) : gtk_image_new_from_icon_name("drive-harddisk", GTK_ICON_SIZE_DIALOG);
    GtkWidget* ebox = gtk_event_box_new();
    gtk_container_add(GTK_CONTAINER(ebox), img);
    g_signal_connect(ebox, "button-press-event", G_CALLBACK(on_about_icon_click), dlg);

    GtkWidget* lbl = gtk_label_new(tr(
        "SCSI-Hasi v1.0 für Linux (GTK3 + SG_IO)\n"
        "Universeller SCSI-Bus-Manager & Raw-Pass-Through-Tool\n\n"
        "Copyright (c) 2026 Tom Conrads & Gemini (GPL-3.0)\n"
        "HAFTUNGSAUSSCHLUSS: Nutzung auf eigenes Risiko!",
        "SCSI-Hasi v1.0 for Linux (GTK3 + SG_IO)\n"
        "Universal SCSI Bus Manager & Raw Pass-Through Utility\n\n"
        "Copyright (c) 2026 Tom Conrads & Gemini (GPL-3.0)\n"
        "DISCLAIMER: Use at your own risk!"));
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0);

    gtk_box_pack_start(GTK_BOX(hbox), ebox, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), lbl, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), hbox, TRUE, TRUE, 0);
    gtk_widget_show_all(dlg);
    gtk_dialog_run(GTK_DIALOG(dlg));
    if (GTK_IS_WIDGET(dlg)) gtk_widget_destroy(dlg);
}

static void on_lang(GtkWidget* w, gpointer data) {
    g_en = !g_en;
    update_ui_lang();
}

static void on_tray_click(GtkStatusIcon* icon, gpointer data) {
    gtk_widget_show_all(g_win);
    gtk_window_present(GTK_WINDOW(g_win));
}

static void on_hide(GtkWidget* w, gpointer data) {
    if (!g_tray) {
        G_GNUC_BEGIN_IGNORE_DEPRECATIONS
        g_tray = gtk_status_icon_new_from_file("/usr/share/pixmaps/scsi-hasi.png");
        gtk_status_icon_set_tooltip_text(g_tray, "SCSI-Hasi");
        g_signal_connect(g_tray, "activate", G_CALLBACK(on_tray_click), NULL);
        G_GNUC_END_IGNORE_DEPRECATIONS
    }
    gtk_widget_hide(g_win);
}

int main(int argc, char** argv) {
    gtk_init(&argc, &argv);
    g_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_default_size(GTK_WINDOW(g_win), 780, 470);
    gtk_window_set_icon_from_file(GTK_WINDOW(g_win), "/usr/share/pixmaps/scsi-hasi.png", NULL);
    g_signal_connect(g_win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget* vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(vbox), 10);
    gtk_container_add(GTK_CONTAINER(g_win), vbox);

    GtkWidget* top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    g_combo = gtk_combo_box_text_new();
    g_bRescan = gtk_button_new(); g_bLang = gtk_button_new(); g_bHide = gtk_button_new(); g_bAbout = gtk_button_new();
    gtk_box_pack_start(GTK_BOX(top), g_combo, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(top), g_bRescan, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top), g_bLang, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top), g_bHide, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top), g_bAbout, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), top, FALSE, FALSE, 0);

    g_store = gtk_tree_store_new(6, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT);
    g_tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(g_store));
    const char* cols[] = {"ID", "Vendor", "Model", "Rev", "Device Node / Capacity"};
    for (int c = 0; c < 5; c++) {
        GtkCellRenderer* r = gtk_cell_renderer_text_new();
        GtkTreeViewColumn* col = gtk_tree_view_column_new_with_attributes(cols[c], r, "text", c, NULL);
        gtk_tree_view_append_column(GTK_TREE_VIEW(g_tree), col);
    }
    GtkWidget* scr = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scr), g_tree);
    gtk_box_pack_start(GTK_BOX(vbox), scr, TRUE, TRUE, 0);

    GtkWidget* bot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    g_bEject = gtk_button_new(); g_bSwp = gtk_button_new(); g_bFmt = gtk_button_new();
    g_bLLFmt = gtk_button_new(); g_bBackup = gtk_button_new(); g_bSpeed = gtk_button_new();
    gtk_box_pack_start(GTK_BOX(bot), g_bEject, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bot), g_bSwp, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bot), g_bFmt, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bot), g_bLLFmt, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bot), g_bBackup, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bot), g_bSpeed, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), bot, FALSE, FALSE, 0);

    g_prog = gtk_progress_bar_new();
    gtk_box_pack_start(GTK_BOX(vbox), g_prog, FALSE, FALSE, 0);

    g_status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(g_status), 0.0);
    gtk_box_pack_start(GTK_BOX(vbox), g_status, FALSE, FALSE, 2);

    g_signal_connect(g_combo, "changed", G_CALLBACK(refresh_tree), NULL);
    g_signal_connect(g_tree, "row-activated", G_CALLBACK(on_row_activated), NULL);
    g_signal_connect(g_bRescan, "clicked", G_CALLBACK(on_rescan), NULL);
    g_signal_connect(g_bLang, "clicked", G_CALLBACK(on_lang), NULL);
    g_signal_connect(g_bHide, "clicked", G_CALLBACK(on_hide), NULL);
    g_signal_connect(g_bAbout, "clicked", G_CALLBACK(on_about), NULL);
    g_signal_connect(g_bEject, "clicked", G_CALLBACK(on_eject), NULL);
    g_signal_connect(g_bSwp, "clicked", G_CALLBACK(on_swp), NULL);
    g_signal_connect(g_bFmt, "clicked", G_CALLBACK(on_format), NULL);
    g_signal_connect(g_bLLFmt, "clicked", G_CALLBACK(on_llfmt), NULL);
    g_signal_connect(g_bBackup, "clicked", G_CALLBACK(on_backup), NULL);
    g_signal_connect(g_bSpeed, "clicked", G_CALLBACK(on_speed), NULL);

    update_ui_lang();
    scan_hosts_and_devices();
    refresh_tree();
    set_status(tr("Bereit — Nutzung auf eigenes Risiko. Doppelklick auf Laufwerk für Details.",
                  "Ready — Use at your own risk. Double-click a drive for details."));

    gtk_widget_show_all(g_win);
    gtk_widget_hide(g_prog);
    gtk_main();
    return 0;
}
