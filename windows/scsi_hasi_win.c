#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <setupapi.h>
#include <winioctl.h>
#include <ntddscsi.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <wchar.h>

#define IDC_CTRL_COMBO    101
#define IDC_RESCAN_BTN    102
#define IDC_LANG_BTN      103
#define IDC_HIDE_BTN      104
#define IDC_ABOUT_BTN     105
#define IDC_TREEVIEW      106
#define IDC_EJECT_BTN     107
#define IDC_MODESEL_BTN   108
#define IDC_FORMAT_BTN    109
#define IDC_LLFMT_BTN     110
#define IDC_BACKUP_BTN    111
#define IDC_SPEED_BTN     112
#define IDC_PROGRESS      113
#define IDC_STATUS        114

#define IDD_FMT_SCHEME    201
#define IDD_FMT_FS        202
#define IDD_FMT_BLOCK     203
#define IDD_FMT_LABEL     204
#define IDD_FMT_QUICK     205
#define IDD_FMT_OK        206
#define IDD_FMT_CANCEL    207

#define IDM_TRAY_SHOW     401
#define IDM_TRAY_EXIT     402
#define WM_TRAYICON       (WM_USER + 1)
#define WM_WORKER_DONE    (WM_USER + 2)

typedef struct {
    int port;
    wchar_t name[160];
    BOOL isSataOrSystem;
} ScsiController;

typedef struct {
    int num;
    ULONGLONG offset;
    ULONGLONG length;
    wchar_t type[64];
    wchar_t letter[8];
} DiskPart;

typedef struct {
    int port, path, target, lun;
    wchar_t vendor[16];
    wchar_t product[32];
    wchar_t rev[16];
    UCHAR devType;
    int physDrive;
    wchar_t devNode[64];
    ULONGLONG sizeBytes;
    BOOL isSystemLocked;
    DiskPart parts[16];
    int partCount;
} ScsiDevice;

typedef struct {
    int mode; // 0 = ZeroFill, 1 = CDB 0x04, 2 = Backup, 3 = Format
    ScsiDevice dev;
    wchar_t outPath[MAX_PATH];
    int schemeIdx;
    int fsIdx;
    int blockIdx;
    wchar_t volLabel[64];
    BOOL quickFmt;
} WorkerArgs;

static ScsiController g_ctrls[16];
static int g_ctrlCount = 0;
static ScsiDevice g_devs[64];
static int g_devCount = 0;
static BOOL g_en = FALSE;
static BOOL g_busy = FALSE;
static wchar_t g_workerMsg[256];

static HWND g_hwnd, g_combo, g_tree, g_prog, g_status;
static HWND g_bRescan, g_bLang, g_bHide, g_bAbout, g_bEject, g_bModeSel, g_bFmt, g_bLLFmt, g_bBackup, g_bSpeed;
static HICON g_icon;
static NOTIFYICONDATAW nid;

static const wchar_t* tr(const wchar_t* de, const wchar_t* en) { return g_en ? en : de; }
static void setStatus(const wchar_t* txt) { SetWindowTextW(g_status, txt); }

static void setBusy(BOOL busy) {
    g_busy = busy;
    ShowWindow(g_prog, busy ? SW_SHOW : SW_HIDE);
    SendMessageW(g_prog, PBM_SETMARQUEE, busy ? TRUE : FALSE, 30);
    HWND btns[] = {g_bRescan, g_bEject, g_bModeSel, g_bFmt, g_bLLFmt, g_bBackup, g_bSpeed};
    for (int i = 0; i < 7; i++) EnableWindow(btns[i], !busy);
}

static const wchar_t* typeName(UCHAR t) {
    switch (t & 0x1F) {
        case 0x00: return L"Disk";
        case 0x01: return L"Tape";
        case 0x05: return L"CD/DVD";
        case 0x06: return L"Scanner";
        case 0x07: return L"MO Drive";
        default:   return L"SCSI Device";
    }
}

static void updateLanguageUI(void) {
    SetWindowTextW(g_hwnd, tr(L"SCSI-Hasi — Universeller SCSI-Bus-Manager (Windows)",
                              L"SCSI-Hasi — Universal SCSI Bus Manager (Windows)"));
    SetWindowTextW(g_bRescan,  tr(L"Bus scannen",        L"Rescan Bus"));
    SetWindowTextW(g_bLang,    g_en ? L"Deutsch" : L"English");
    SetWindowTextW(g_bHide,    tr(L"Ausblenden",         L"Hide Window"));
    SetWindowTextW(g_bAbout,   tr(L"Info",               L"About"));
    SetWindowTextW(g_bEject,   tr(L"Auswerfen / Stop",   L"Eject / Spin-Down"));
    SetWindowTextW(g_bModeSel, tr(L"SWP entsperren",     L"SWP Unlock (0x15)"));
    SetWindowTextW(g_bFmt,     tr(L"Formatieren...",     L"Format..."));
    SetWindowTextW(g_bLLFmt,   tr(L"LL-Format (00/04)",  L"LL-Format (00/04)"));
    SetWindowTextW(g_bBackup,  tr(L"1:1 Backup (.img)",  L"1:1 Backup (.img)"));
    SetWindowTextW(g_bSpeed,   tr(L"Speed-Test (MB/s)",  L"Speed Test (MB/s)"));
}

static void dismountAndUnlockDisk(ScsiDevice* d) {
    for (int p = 0; p < d->partCount; p++) {
        if (d->parts[p].letter[0]) {
            wchar_t vp[16];
            swprintf(vp, 16, L"\\\\.\\%c:", d->parts[p].letter[0]);
            HANDLE hv = CreateFileW(vp, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (hv != INVALID_HANDLE_VALUE) {
                DWORD r = 0;
                DeviceIoControl(hv, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &r, NULL);
                DeviceIoControl(hv, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &r, NULL);
                CloseHandle(hv);
            }
        }
    }
    if (d->devNode[0]) {
        HANDLE hd = CreateFileW(d->devNode, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (hd != INVALID_HANDLE_VALUE) {
            DWORD r = 0;
            DeviceIoControl(hd, IOCTL_DISK_DELETE_DRIVE_LAYOUT, NULL, 0, NULL, 0, &r, NULL);
            DeviceIoControl(hd, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &r, NULL);
            CloseHandle(hd);
        }
    }
}

static BOOL sendScsiCdbDev(ScsiDevice* d, UCHAR* cdb, UCHAR cdbLen, UCHAR dataIn, void* buf, ULONG bufLen, UCHAR* senseOut) {
    wchar_t portPath[32];
    swprintf(portPath, 32, L"\\\\.\\Scsi%d:", d->port);
    HANDLE h = CreateFileW(portPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE && d->devNode[0]) {
        h = CreateFileW(d->devNode, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    }
    if (h == INVALID_HANDLE_VALUE) return FALSE;

    struct {
        SCSI_PASS_THROUGH_DIRECT spt;
        ULONG filler;
        UCHAR sense[32];
    } req;
    ZeroMemory(&req, sizeof(req));
    req.spt.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
    req.spt.PathId = (UCHAR)d->path;
    req.spt.TargetId = (UCHAR)d->target;
    req.spt.Lun = (UCHAR)d->lun;
    req.spt.CdbLength = cdbLen;
    req.spt.SenseInfoLength = sizeof(req.sense);
    req.spt.DataIn = dataIn;
    req.spt.DataTransferLength = bufLen;
    req.spt.TimeOutValue = 3600;
    req.spt.DataBuffer = buf;
    req.spt.SenseInfoOffset = sizeof(SCSI_PASS_THROUGH_DIRECT) + sizeof(ULONG);
    memcpy(req.spt.Cdb, cdb, cdbLen);

    DWORD ret = 0;
    BOOL ok = DeviceIoControl(h, IOCTL_SCSI_PASS_THROUGH_DIRECT, &req, sizeof(req), &req, sizeof(req), &ret, NULL);
    if (senseOut) memcpy(senseOut, req.sense, 32);
    CloseHandle(h);
    return ok && (req.spt.ScsiStatus == 0);
}

static void resolveControllerNames(void) {
    GUID scsiGuid = {0x4D36E97B, 0xE325, 0x11CE, {0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18}};
    HDEVINFO hDevInfo = SetupDiGetClassDevsW(&scsiGuid, NULL, NULL, DIGCF_PRESENT);
    if (hDevInfo == INVALID_HANDLE_VALUE) return;

    SP_DEVINFO_DATA devData = {sizeof(SP_DEVINFO_DATA)};
    for (DWORD i = 0; SetupDiEnumDeviceInfo(hDevInfo, i, &devData); i++) {
        wchar_t desc[128] = {0};
        SetupDiGetDeviceRegistryPropertyW(hDevInfo, &devData, SPDRP_DEVICEDESC, NULL, (PBYTE)desc, sizeof(desc), NULL);
        if (desc[0] == 0) continue;
        if (wcsstr(desc, L"Speicher") != NULL || wcsstr(desc, L"Storage Spaces") != NULL || wcsstr(desc, L"iSCSI") != NULL) continue;

        BOOL isSata = (wcsstr(desc, L"SATA") != NULL || wcsstr(desc, L"AHCI") != NULL || wcsstr(desc, L"NVMe") != NULL || wcsstr(desc, L"IDE") != NULL);
        for (int c = 0; c < g_ctrlCount; c++) {
            if (wcsstr(g_ctrls[c].name, L"SCSI Port") != NULL) {
                if ((isSata && g_ctrls[c].port == 0) || (!isSata && g_ctrls[c].port > 0)) {
                    swprintf(g_ctrls[c].name, 160, L"%s (\\\\.\\Scsi%d:)%s", desc, g_ctrls[c].port, isSata ? L" [SATA/Intern]" : L"");
                    g_ctrls[c].isSataOrSystem = isSata;
                }
            }
        }
    }
    SetupDiDestroyDeviceInfoList(hDevInfo);
}

static void mapDriveLetters(void) {
    DWORD mask = GetLogicalDrives();
    for (int L = 0; L < 26; L++) {
        if (!(mask & (1 << L))) continue;
        wchar_t volPath[16];
        swprintf(volPath, 16, L"\\\\.\\%c:", L'A' + L);
        HANDLE h = CreateFileW(volPath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;

        VOLUME_DISK_EXTENTS ext = {0};
        DWORD ret = 0;
        if (DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, &ext, sizeof(ext), &ret, NULL) && ext.NumberOfDiskExtents > 0) {
            DWORD diskNum = ext.Extents[0].DiskNumber;
            ULONGLONG startOff = ext.Extents[0].StartingOffset.QuadPart;
            for (int i = 0; i < g_devCount; i++) {
                if (g_devs[i].physDrive == (int)diskNum) {
                    if (L'A' + L == L'C') g_devs[i].isSystemLocked = TRUE;
                    for (int p = 0; p < g_devs[i].partCount; p++) {
                        if (g_devs[i].parts[p].offset == startOff) {
                            swprintf(g_devs[i].parts[p].letter, 8, L"%c:\\", L'A' + L);
                        }
                    }
                }
            }
        }
        CloseHandle(h);
    }
}

static void mapPhysicalDrives(void) {
    for (int d = 0; d < 32; d++) {
        wchar_t path[64];
        swprintf(path, 64, L"\\\\.\\PhysicalDrive%d", d);
        HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;

        SCSI_ADDRESS addr;
        DWORD ret = 0;
        if (DeviceIoControl(h, IOCTL_SCSI_GET_ADDRESS, NULL, 0, &addr, sizeof(addr), &ret, NULL)) {
            GET_LENGTH_INFORMATION lenInfo = {0};
            DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &lenInfo, sizeof(lenInfo), &ret, NULL);

            BYTE layoutBuf[8192] = {0};
            BOOL hasLayout = DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, layoutBuf, sizeof(layoutBuf), &ret, NULL);

            for (int i = 0; i < g_devCount; i++) {
                if (g_devs[i].port == addr.PortNumber && g_devs[i].path == addr.PathId &&
                    g_devs[i].target == addr.TargetId && g_devs[i].lun == addr.Lun) {
                    g_devs[i].physDrive = d;
                    swprintf(g_devs[i].devNode, 64, L"\\\\.\\PhysicalDrive%d", d);
                    g_devs[i].sizeBytes = lenInfo.Length.QuadPart;
                    if (d == 0) g_devs[i].isSystemLocked = TRUE;

                    if (hasLayout) {
                        PDRIVE_LAYOUT_INFORMATION_EX lay = (PDRIVE_LAYOUT_INFORMATION_EX)layoutBuf;
                        for (DWORD p = 0; p < lay->PartitionCount && g_devs[i].partCount < 16; p++) {
                            PARTITION_INFORMATION_EX* pi = &lay->PartitionEntry[p];
                            if (pi->PartitionLength.QuadPart == 0) continue;
                            DiskPart* dp = &g_devs[i].parts[g_devs[i].partCount++];
                            dp->num = pi->PartitionNumber;
                            dp->offset = pi->StartingOffset.QuadPart;
                            dp->length = pi->PartitionLength.QuadPart;
                            if (lay->PartitionStyle == PARTITION_STYLE_GPT) {
                                if (pi->Gpt.Name[0]) wcscpy(dp->type, pi->Gpt.Name);
                                else wcscpy(dp->type, L"GPT Partition");
                            } else {
                                swprintf(dp->type, 64, L"MBR Type 0x%02X", pi->Mbr.PartitionType);
                            }
                        }
                    }
                }
            }
        }
        CloseHandle(h);
    }
    mapDriveLetters();
}

static void scanBuses(void) {
    g_ctrlCount = 0;
    g_devCount = 0;
    SendMessageW(g_combo, CB_RESETCONTENT, 0, 0);

    for (int p = 0; p < 16; p++) {
        wchar_t scsiPath[32];
        swprintf(scsiPath, 32, L"\\\\.\\Scsi%d:", p);
        HANDLE h = CreateFileW(scsiPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;

        g_ctrls[g_ctrlCount].port = p;
        swprintf(g_ctrls[g_ctrlCount].name, 160, L"SCSI Port %d (\\\\.\\Scsi%d:)", p, p);
        g_ctrls[g_ctrlCount].isSataOrSystem = (p == 0);
        g_ctrlCount++;

        BYTE buf[16384] = {0};
        DWORD ret = 0;
        if (DeviceIoControl(h, IOCTL_SCSI_GET_INQUIRY_DATA, NULL, 0, buf, sizeof(buf), &ret, NULL)) {
            PSCSI_ADAPTER_BUS_INFO adapterInfo = (PSCSI_ADAPTER_BUS_INFO)buf;
            for (UCHAR b = 0; b < adapterInfo->NumberOfBuses; b++) {
                ULONG offset = adapterInfo->BusData[b].InquiryDataOffset;
                while (offset != 0 && offset < ret && g_devCount < 64) {
                    PSCSI_INQUIRY_DATA inq = (PSCSI_INQUIRY_DATA)(buf + offset);
                    ScsiDevice* dev = &g_devs[g_devCount++];
                    ZeroMemory(dev, sizeof(ScsiDevice));
                    dev->port = p;
                    dev->path = inq->PathId;
                    dev->target = inq->TargetId;
                    dev->lun = inq->Lun;
                    dev->physDrive = -1;
                    dev->isSystemLocked = (p == 0);
                    dev->devType = inq->InquiryData[0] & 0x1F;
                    MultiByteToWideChar(CP_ACP, 0, (char*)&inq->InquiryData[8], 8, dev->vendor, 15);
                    MultiByteToWideChar(CP_ACP, 0, (char*)&inq->InquiryData[16], 16, dev->product, 31);
                    MultiByteToWideChar(CP_ACP, 0, (char*)&inq->InquiryData[32], 4, dev->rev, 15);
                    offset = inq->NextInquiryDataOffset;
                }
            }
        }
        CloseHandle(h);
    }
    resolveControllerNames();
    mapPhysicalDrives();

    int defaultSel = 0;
    for (int c = 0; c < g_ctrlCount; c++) {
        SendMessageW(g_combo, CB_ADDSTRING, 0, (LPARAM)g_ctrls[c].name);
        if (!g_ctrls[c].isSataOrSystem && defaultSel == 0) defaultSel = c;
    }
    if (g_ctrlCount > 0) SendMessageW(g_combo, CB_SETCURSEL, defaultSel, 0);
}

static void refreshTree(void) {
    TreeView_DeleteAllItems(g_tree);
    int idx = (int)SendMessageW(g_combo, CB_GETCURSEL, 0, 0);
    if (idx < 0 || idx >= g_ctrlCount) return;
    int selPort = g_ctrls[idx].port;

    for (int i = 0; i < g_devCount; i++) {
        if (g_devs[i].port != selPort) continue;
        wchar_t label[256];
        if (g_devs[i].physDrive >= 0) {
            double gb = (double)g_devs[i].sizeBytes / 1e9;
            swprintf(label, 256, L"[ID %d:%d] %s %s (%s) — PhysicalDrive%d (%.2f GB)%s",
                     g_devs[i].target, g_devs[i].lun, g_devs[i].vendor, g_devs[i].product,
                     typeName(g_devs[i].devType), g_devs[i].physDrive, gb,
                     g_devs[i].isSystemLocked ? L"  [SYSTEM / SATA LOCKED]" : L"");
        } else {
            swprintf(label, 256, L"[ID %d:%d] %s %s (%s) — Raw SCSI Target",
                     g_devs[i].target, g_devs[i].lun, g_devs[i].vendor, g_devs[i].product, typeName(g_devs[i].devType));
        }

        TVINSERTSTRUCTW tvi = {0};
        tvi.hParent = TVI_ROOT;
        tvi.hInsertAfter = TVI_LAST;
        tvi.item.mask = TVIF_TEXT | TVIF_PARAM;
        tvi.item.pszText = label;
        tvi.item.lParam = i;
        HTREEITEM hRoot = TreeView_InsertItem(g_tree, &tvi);

        for (int p = 0; p < g_devs[i].partCount; p++) {
            wchar_t pLabel[256];
            double pGb = (double)g_devs[i].parts[p].length / 1e9;
            swprintf(pLabel, 256, L"Partition %d: %s  (%.2f GB)  %s",
                     g_devs[i].parts[p].num, g_devs[i].parts[p].type, pGb,
                     g_devs[i].parts[p].letter[0] ? g_devs[i].parts[p].letter : L"");
            TVINSERTSTRUCTW tvp = {0};
            tvp.hParent = hRoot;
            tvp.hInsertAfter = TVI_LAST;
            tvp.item.mask = TVIF_TEXT | TVIF_PARAM;
            tvp.item.pszText = pLabel;
            tvp.item.lParam = i;
            TreeView_InsertItem(g_tree, &tvp);
        }
        TreeView_Expand(g_tree, hRoot, TVE_EXPAND);
    }
}

static ScsiDevice* getSelectedDevice(void) {
    HTREEITEM hSel = TreeView_GetSelection(g_tree);
    if (!hSel) return NULL;
    TVITEMW tvi = {0};
    tvi.mask = TVIF_PARAM;
    tvi.hItem = hSel;
    if (TreeView_GetItem(g_tree, &tvi) && tvi.lParam >= 0 && tvi.lParam < g_devCount) {
        return &g_devs[tvi.lParam];
    }
    return NULL;
}

static BOOL checkWritableTarget(ScsiDevice* d, BOOL allowRawTarget) {
    if (!d || (!allowRawTarget && d->physDrive < 0)) {
        setStatus(tr(L"Kein passendes SCSI-Laufwerk ausgewählt.", L"No matching SCSI drive selected."));
        return FALSE;
    }
    if (d->isSystemLocked) {
        MessageBoxW(g_hwnd,
            tr(L"SICHERHEITSSPERRE:\nDieses Laufwerk gehört zum internen SATA/System-Bus (oder enthält C:\\) und ist zum Schutz deiner macOS/Linux/Windows-Daten gesperrt!",
               L"SAFETY LOCK:\nThis drive belongs to the internal SATA/System bus (or contains C:\\) and is locked to protect your macOS/Linux/Windows data!"),
            L"SCSI-Hasi Safety Lock", MB_OK | MB_ICONSTOP);
        return FALSE;
    }
    return TRUE;
}

static void inspectSelected(void) {
    ScsiDevice* d = getSelectedDevice();
    if (!d) return;
    UCHAR ms[16] = {0}, sense[32] = {0};
    UCHAR cdb[6] = {0x1A, 0x00, 0x3F, 0x00, 16, 0x00};
    BOOL wp = FALSE;
    if (sendScsiCdbDev(d, cdb, 6, SCSI_IOCTL_DATA_IN, ms, 16, sense)) {
        wp = (ms[2] & 0x80) != 0;
    }
    wchar_t info[512];
    swprintf(info, 512,
        tr(L"SCSI Port %d | Bus %d | ID %d | LUN %d\nHersteller: %s\nModell: %s\nRevision: %s\nKapazität: %.2f GB\nNode: %s\nHardware-Schreibschutz (WP): %s",
           L"SCSI Port %d | Bus %d | ID %d | LUN %d\nVendor: %s\nModel: %s\nRevision: %s\nCapacity: %.2f GB\nNode: %s\nHardware Write-Protect (WP): %s"),
        d->port, d->path, d->target, d->lun, d->vendor, d->product, d->rev,
        (double)d->sizeBytes / 1e9,
        d->devNode[0] ? d->devNode : L"Raw Target",
        wp ? tr(L"JA (Gesperrt)", L"YES (Locked)") : tr(L"Nein (Beschreibbar)", L"No (Writable)"));
    MessageBoxW(g_hwnd, info, L"SCSI-Hasi Inspector", MB_OK | MB_ICONINFORMATION);
}

static DWORD WINAPI workerThreadProc(LPVOID lp) {
    WorkerArgs* wa = (WorkerArgs*)lp;

    if (wa->mode == 0) {
        dismountAndUnlockDisk(&wa->dev);
        HANDLE h = CreateFileW(wa->dev.devNode, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            swprintf(g_workerMsg, 256, tr(L"Fehler beim Öffnen des Laufwerks (Code %lu).", L"Failed to open drive (Error %lu)."), GetLastError());
        } else {
            BYTE* zero = (BYTE*)calloc(1, 1024 * 1024);
            DWORD bw = 0;
            ULONGLONG total = 0;
            int lastPct = -1;
            while (WriteFile(h, zero, 1024 * 1024, &bw, NULL) && bw > 0) {
                total += bw;
                if (wa->dev.sizeBytes > 0) {
                    int pct = (int)((total * 100ULL) / wa->dev.sizeBytes);
                    if (pct > 100) pct = 100;
                    if (pct != lastPct) {
                        lastPct = pct;
                        wchar_t pmsg[128];
                        swprintf(pmsg, 128, L"Zero-Fill (0x00): %d%% (%llu / %llu MB)...", pct, total / 1048576ULL, wa->dev.sizeBytes / 1048576ULL);
                        setStatus(pmsg);
                    }
                }
            }
            free(zero);
            CloseHandle(h);
            swprintf(g_workerMsg, 256, tr(L"Zero-Fill abgeschlossen (%llu MB mit 0x00 beschrieben).", L"Zero-Fill finished (%llu MB written with 0x00)."), total / (1024 * 1024));
        }
    } else if (wa->mode == 1) {
        dismountAndUnlockDisk(&wa->dev);
        UCHAR cdb[6] = {0x04, 0x02, 0, 0, 0, 0}, sense[32] = {0};
        BOOL ok = sendScsiCdbDev(&wa->dev, cdb, 6, SCSI_IOCTL_DATA_UNSPECIFIED, NULL, 0, sense);
        if (ok) {
            for (int t = 0; t < 1800; t++) {
                Sleep(2000);
                UCHAR req[6] = {0x03, 0, 0, 0, 32, 0}, sb[32] = {0};
                sendScsiCdbDev(&wa->dev, req, 6, SCSI_IOCTL_DATA_IN, sb, 32, NULL);
                if ((sb[2] & 0x0F) == 0x02 && sb[12] == 0x04 && sb[13] == 0x04) {
                    int pct = ((sb[16] << 8) | sb[17]) * 100 / 65535;
                    wchar_t pmsg[128];
                    swprintf(pmsg, 128, L"SCSI FORMAT UNIT (0x04): %d%%...", pct);
                    setStatus(pmsg);
                    continue;
                }
                break;
            }
        }
        swprintf(g_workerMsg, 256, L"SCSI FORMAT UNIT (0x04 Immed): %s (SenseKey=0x%X ASC=0x%02X)", ok ? L"SUCCESS" : L"Rejected", sense[2] & 0x0F, sense[12]);
    } else if (wa->mode == 2) {
        HANDLE hIn = CreateFileW(wa->dev.devNode, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        HANDLE hOut = CreateFileW(wa->outPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hIn != INVALID_HANDLE_VALUE && hOut != INVALID_HANDLE_VALUE) {
            BYTE* buf = (BYTE*)malloc(1024 * 1024);
            DWORD br = 0, bw = 0;
            ULONGLONG total = 0;
            while (ReadFile(hIn, buf, 1024 * 1024, &br, NULL) && br > 0) {
                WriteFile(hOut, buf, br, &bw, NULL);
                total += br;
            }
            free(buf);
            swprintf(g_workerMsg, 256, tr(L"1:1 Backup abgeschlossen (%llu MB).", L"1:1 Backup complete (%llu MB)."), total / (1024 * 1024));
        } else {
            wcscpy(g_workerMsg, tr(L"Backup-Datei konnte nicht geöffnet werden.", L"Could not open backup file."));
        }
        if (hIn != INVALID_HANDLE_VALUE) CloseHandle(hIn);
        if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
    } else if (wa->mode == 3) {
        dismountAndUnlockDisk(&wa->dev);
        const wchar_t* fsNames[] = {L"exfat", L"ntfs", L"fat32", L"refs", L"ext2", L"ext3", L"ext4", L"reiserfs", L"xfs", L"btrfs"};
        const wchar_t* unitArg[] = {L"", L"unit=512", L"unit=1024", L"unit=2048", L"unit=4096", L"unit=8192", L"unit=16k", L"unit=32k", L"unit=64k"};
        const wchar_t* fs = fsNames[wa->fsIdx];

        if (wa->fsIdx >= 4) {
            STARTUPINFOW si = {sizeof(si)}; PROCESS_INFORMATION pi = {0};
            if (!CreateProcessW(NULL, L"wsl.exe --status", NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                swprintf(g_workerMsg, 256,
                    tr(L"Für %s wird WSL/mkfs.%s sowie ein Windows-Dateisystemtreiber (z.B. Ext2Fsd / Paragon) benötigt.",
                       L"%s requires WSL/mkfs.%s plus a Windows filesystem driver (e.g. Ext2Fsd / Paragon)."), fs, fs);
                free(wa);
                PostMessageW(g_hwnd, WM_WORKER_DONE, 0, 0);
                return 0;
            }
            CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
        }

        wchar_t scriptPath[MAX_PATH];
        GetTempPathW(MAX_PATH, scriptPath);
        wcscat(scriptPath, L"scsi_hasi_diskpart.txt");
        FILE* f = _wfopen(scriptPath, L"wt");
        if (f) {
            fwprintf(f, L"select disk %d\nclean\n", wa->dev.physDrive);
            if (wa->schemeIdx == 0) fwprintf(f, L"convert gpt\ncreate partition primary\n");
            else fwprintf(f, L"convert mbr\ncreate partition primary\n");

            if (wa->fsIdx < 4) {
                fwprintf(f, L"format fs=%s label=\"%s\" %s %s\nassign\n",
                         fs, wa->volLabel[0] ? wa->volLabel : L"SCSI_DISK",
                         unitArg[wa->blockIdx], wa->quickFmt ? L"quick" : L"");
            }
            fclose(f);

            wchar_t cmd[MAX_PATH + 64];
            swprintf(cmd, MAX_PATH + 64, L"/s \"%s\"", scriptPath);
            SHELLEXECUTEINFOW sei = {sizeof(sei)};
            sei.fMask = SEE_MASK_NOCLOSEPROCESS;
            sei.lpFile = L"diskpart.exe";
            sei.lpParameters = cmd;
            sei.nShow = SW_HIDE;
            if (ShellExecuteExW(&sei) && sei.hProcess) {
                WaitForSingleObject(sei.hProcess, 180000);
                CloseHandle(sei.hProcess);
            }
            DeleteFileW(scriptPath);
        }
        wcscpy(g_workerMsg, tr(L"Formatierung & Partitionierung abgeschlossen.", L"Formatting & partitioning completed."));
    }

    free(wa);
    PostMessageW(g_hwnd, WM_WORKER_DONE, 0, 0);
    return 0;
}

static ScsiDevice g_fmtTarget;
static LRESULT CALLBACK FormatDlgProc(HWND hw, UINT m, WPARAM wp, LPARAM lp) {
    static HWND cbScheme, cbFs, cbBlock, edLabel, chkQuick;
    switch (m) {
        case WM_CREATE: {
            HFONT hf = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            wchar_t hdr[160];
            swprintf(hdr, 160, tr(L"Ziel: %s %s (PhysicalDrive%d, %.2f GB) — AUF EIGENES RISIKO!",
                                  L"Target: %s %s (PhysicalDrive%d, %.2f GB) — USE AT YOUR OWN RISK!"),
                     g_fmtTarget.vendor, g_fmtTarget.product, g_fmtTarget.physDrive, (double)g_fmtTarget.sizeBytes / 1e9);
            HWND l0 = CreateWindowW(L"STATIC", hdr, WS_CHILD | WS_VISIBLE, 16, 14, 430, 22, hw, NULL, NULL, NULL);

            HWND l1 = CreateWindowW(L"STATIC", tr(L"Partitionsschema:", L"Partition Scheme:"), WS_CHILD | WS_VISIBLE, 16, 48, 150, 20, hw, NULL, NULL, NULL);
            cbScheme = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 175, 45, 265, 160, hw, (HMENU)IDD_FMT_SCHEME, NULL, NULL);
            SendMessageW(cbScheme, CB_ADDSTRING, 0, (LPARAM)L"GPT (GUID Partition Table)");
            SendMessageW(cbScheme, CB_ADDSTRING, 0, (LPARAM)L"MBR (Master Boot Record / XP)");
            SendMessageW(cbScheme, CB_SETCURSEL, 0, 0);

            HWND l2 = CreateWindowW(L"STATIC", tr(L"Dateisystem:", L"Filesystem:"), WS_CHILD | WS_VISIBLE, 16, 82, 150, 20, hw, NULL, NULL, NULL);
            cbFs = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 175, 79, 265, 240, hw, (HMENU)IDD_FMT_FS, NULL, NULL);
            const wchar_t* fsList[] = {
                L"exFAT (Windows / macOS)", L"NTFS (Windows)", L"FAT32 (Retro / XP / Mac)", L"ReFS (Windows Server)",
                L"ext2 (Linux — Treiber/WSL nötig)", L"ext3 (Linux — Treiber/WSL nötig)", L"ext4 (Linux — Treiber/WSL nötig)",
                L"ReiserFS (Linux — Treiber/WSL nötig)", L"XFS (Linux — Treiber/WSL nötig)", L"Btrfs (Linux — Treiber/WSL nötig)"
            };
            for (int i = 0; i < 10; i++) SendMessageW(cbFs, CB_ADDSTRING, 0, (LPARAM)fsList[i]);
            SendMessageW(cbFs, CB_SETCURSEL, 0, 0);

            HWND l3 = CreateWindowW(L"STATIC", tr(L"Blockgröße / Cluster:", L"Block / Cluster Size:"), WS_CHILD | WS_VISIBLE, 16, 116, 150, 20, hw, NULL, NULL, NULL);
            cbBlock = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 175, 113, 265, 220, hw, (HMENU)IDD_FMT_BLOCK, NULL, NULL);
            const wchar_t* blkList[] = {
                L"Standard (Default)", L"512 Bytes (Server / Legacy)", L"1024 Bytes", L"2048 Bytes",
                L"4096 Bytes (4 KB)", L"8192 Bytes (8 KB)", L"16 KB", L"32 KB", L"64 KB"
            };
            for (int i = 0; i < 9; i++) SendMessageW(cbBlock, CB_ADDSTRING, 0, (LPARAM)blkList[i]);
            SendMessageW(cbBlock, CB_SETCURSEL, 0, 0);

            HWND l4 = CreateWindowW(L"STATIC", tr(L"Volume-Name:", L"Volume Label:"), WS_CHILD | WS_VISIBLE, 16, 150, 150, 20, hw, NULL, NULL, NULL);
            edLabel = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"SCSI_DISK", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 175, 147, 265, 24, hw, (HMENU)IDD_FMT_LABEL, NULL, NULL);

            chkQuick = CreateWindowW(L"BUTTON", tr(L"Schnellformatierung (Quick Format)", L"Quick Format"),
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 175, 180, 265, 22, hw, (HMENU)IDD_FMT_QUICK, NULL, NULL);
            SendMessageW(chkQuick, BM_SETCHECK, BST_CHECKED, 0);

            HWND bOk = CreateWindowW(L"BUTTON", tr(L"Formatieren starten", L"Start Format"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 210, 218, 125, 28, hw, (HMENU)IDD_FMT_OK, NULL, NULL);
            HWND bCa = CreateWindowW(L"BUTTON", tr(L"Abbrechen", L"Cancel"), WS_CHILD | WS_VISIBLE, 345, 218, 95, 28, hw, (HMENU)IDD_FMT_CANCEL, NULL, NULL);

            HWND all[] = {l0, l1, cbScheme, l2, cbFs, l3, cbBlock, l4, edLabel, chkQuick, bOk, bCa};
            for (int k = 0; k < 12; k++) SendMessageW(all[k], WM_SETFONT, (WPARAM)hf, TRUE);
            break;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDD_FMT_CANCEL) {
                DestroyWindow(hw);
            } else if (LOWORD(wp) == IDD_FMT_OK) {
                WorkerArgs* wa = (WorkerArgs*)calloc(1, sizeof(WorkerArgs));
                wa->mode = 3;
                wa->dev = g_fmtTarget;
                wa->schemeIdx = (int)SendMessageW(cbScheme, CB_GETCURSEL, 0, 0);
                wa->fsIdx     = (int)SendMessageW(cbFs, CB_GETCURSEL, 0, 0);
                wa->blockIdx  = (int)SendMessageW(cbBlock, CB_GETCURSEL, 0, 0);
                wa->quickFmt  = (SendMessageW(chkQuick, BM_GETCHECK, 0, 0) == BST_CHECKED);
                GetWindowTextW(edLabel, wa->volLabel, 63);
                DestroyWindow(hw);
                setBusy(TRUE);
                setStatus(tr(L"Partitioniere & formatiere Laufwerk im Hintergrund...", L"Partitioning & formatting drive in background..."));
                CloseHandle(CreateThread(NULL, 0, workerThreadProc, wa, 0, NULL));
            }
            break;
    }
    return DefWindowProcW(hw, m, wp, lp);
}

static void openFormatDialog(ScsiDevice* d) {
    g_fmtTarget = *d;
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = FormatDlgProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hIcon = g_icon;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"SCSIHasiFmtClass";
    RegisterClassW(&wc);
    CreateWindowW(L"SCSIHasiFmtClass", tr(L"Partitionieren & Formatieren", L"Partition & Format"),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 470, 295, g_hwnd, NULL, GetModuleHandleW(NULL), NULL);
}

static LRESULT CALLBACK EggWndProc(HWND hw, UINT m, WPARAM wp, LPARAM lp) {
    static int rx = 20, dir = 4, gx = 560, step = 0;
    switch (m) {
        case WM_CREATE:
            rx = 20; dir = 4; gx = 560; step = 0;
            SetTimer(hw, 1, 75, NULL);
            break;
        case WM_TIMER: {
            step++;
            rx += dir;
            if (rx > 230) dir = -4;
            if (rx < 20) dir = 4;
            if (step > 45 && gx > rx + 24) gx -= 9;
            if (step == 95) {
                RECT rc; GetWindowRect(hw, &rc);
                for (int s = 0; s < 12; s++) {
                    SetWindowPos(hw, NULL, rc.left + ((s % 2) ? 10 : -10), rc.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
                    Sleep(25);
                }
                SetWindowPos(hw, NULL, rc.left, rc.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            InvalidateRect(hw, NULL, FALSE);
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hw, &ps);
            RECT r; GetClientRect(hw, &r);
            FillRect(hdc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(120, 255, 120));
            const wchar_t* title = tr(L"Monty Python — Das Killerkaninchen von Caerbannog",
                                      L"Monty Python — Killer Rabbit of Caerbannog");
            TextOutW(hdc, 20, 16, title, (int)wcslen(title));

            const wchar_t* line = L"";
            if (step < 45) {
                SetTextColor(hdc, RGB(255, 230, 120));
                line = tr(L"\"Seht euch nur die Knochen an!\" — Zieht die Heilige Handgranate...",
                          L"\"Look at the bones!\" — Pulling out the Holy Hand Grenade...");
            } else if (step < 95) {
                SetTextColor(hdc, RGB(255, 230, 120));
                line = tr(L"\"Eins... zwei... fünf!\" — \"Drei, Herr!\" — \"DREI!\"",
                          L"\"One... two... five!\" — \"Three, sir!\" — \"THREE!\"");
            } else {
                SetTextColor(hdc, RGB(255, 90, 90));
                line = tr(L"BOOOOM! \"Lauft weg! Lauft weg!\"",
                          L"BOOOOM! \"Run away! Run away!\"");
            }
            TextOutW(hdc, 20, 44, line, (int)wcslen(line));

            int hop = (step % 10 < 5) ? 0 : -12;
            DrawIconEx(hdc, rx, 120 + hop, g_icon, 48, 48, 0, NULL, DI_NORMAL);
            if (step >= 45 && step < 95) {
                HBRUSH gold = CreateSolidBrush(RGB(255, 200, 0));
                SelectObject(hdc, gold);
                Ellipse(hdc, gx, 130, gx + 24, 154);
                DeleteObject(gold);
            }
            EndPaint(hw, &ps);
            break;
        }
        case WM_DESTROY:
            KillTimer(hw, 1);
            break;
    }
    return DefWindowProcW(hw, m, wp, lp);
}

static void launchEasterEgg(void) {
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = EggWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hIcon = g_icon;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"SCSIHasiEggClass";
    RegisterClassW(&wc);
    CreateWindowW(L"SCSIHasiEggClass",
        tr(L"Die Heilige Handgranate von Antiochia", L"Holy Hand Grenade of Antioch"),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 620, 240, g_hwnd, NULL, GetModuleHandleW(NULL), NULL);
}

static int g_aboutIconClicks = 0;
static LRESULT CALLBACK AboutWndProc(HWND hw, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_CREATE: {
            g_aboutIconClicks = 0;
            HFONT hf = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            HWND ic = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ICON | SS_NOTIFY, 20, 20, 64, 64, hw, (HMENU)901, NULL, NULL);
            SendMessageW(ic, STM_SETICON, (WPARAM)g_icon, 0);
            HWND tx = CreateWindowW(L"STATIC",
                tr(L"SCSI-Hasi v1.0 für Windows (XP / 7 / 10 / 11)\n"
                   L"Universeller SCSI-Bus-Manager & Raw-Pass-Through-Tool\n\n"
                   L"Copyright (c) 2026 Tom Conrads & Gemini (GPL-3.0)\n"
                   L"HAFTUNGSAUSSCHLUSS: Nutzung auf eigenes Risiko!",
                   L"SCSI-Hasi v1.0 for Windows (XP / 7 / 10 / 11)\n"
                   L"Universal SCSI Bus Manager & Raw Pass-Through Utility\n\n"
                   L"Copyright (c) 2026 Tom Conrads & Gemini (GPL-3.0)\n"
                   L"DISCLAIMER: Use at your own risk!"),
                WS_CHILD | WS_VISIBLE, 100, 18, 360, 100, hw, NULL, NULL, NULL);
            HWND ok = CreateWindowW(L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 370, 125, 85, 26, hw, (HMENU)IDOK, NULL, NULL);
            SendMessageW(tx, WM_SETFONT, (WPARAM)hf, TRUE);
            SendMessageW(ok, WM_SETFONT, (WPARAM)hf, TRUE);
            break;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == 901) {
                g_aboutIconClicks++;
                if (g_aboutIconClicks >= 3) {
                    DestroyWindow(hw);
                    launchEasterEgg();
                }
            } else if (LOWORD(wp) == IDOK) {
                DestroyWindow(hw);
            }
            break;
    }
    return DefWindowProcW(hw, m, wp, lp);
}

static void showAboutDialog(void) {
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = AboutWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hIcon = g_icon;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"SCSIHasiAboutClass";
    RegisterClassW(&wc);
    CreateWindowW(L"SCSIHasiAboutClass", tr(L"Über SCSI-Hasi", L"About SCSI-Hasi"),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 485, 198, g_hwnd, NULL, GetModuleHandleW(NULL), NULL);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            HFONT hf = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            g_combo   = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 14, 14, 390, 200, hwnd, (HMENU)IDC_CTRL_COMBO, NULL, NULL);
            g_bRescan = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 412, 13, 95, 26, hwnd, (HMENU)IDC_RESCAN_BTN, NULL, NULL);
            g_bLang   = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 513, 13, 72, 26, hwnd, (HMENU)IDC_LANG_BTN, NULL, NULL);
            g_bHide   = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 591, 13, 75, 26, hwnd, (HMENU)IDC_HIDE_BTN, NULL, NULL);
            g_bAbout  = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 672, 13, 56, 26, hwnd, (HMENU)IDC_ABOUT_BTN, NULL, NULL);

            g_tree = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
                WS_CHILD | WS_VISIBLE | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS,
                14, 50, 714, 262, hwnd, (HMENU)IDC_TREEVIEW, NULL, NULL);

            g_bEject   = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 14,  324, 118, 28, hwnd, (HMENU)IDC_EJECT_BTN, NULL, NULL);
            g_bModeSel = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 137, 324, 115, 28, hwnd, (HMENU)IDC_MODESEL_BTN, NULL, NULL);
            g_bFmt     = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 257, 324, 110, 28, hwnd, (HMENU)IDC_FORMAT_BTN, NULL, NULL);
            g_bLLFmt   = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 372, 324, 118, 28, hwnd, (HMENU)IDC_LLFMT_BTN, NULL, NULL);
            g_bBackup  = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 495, 324, 115, 28, hwnd, (HMENU)IDC_BACKUP_BTN, NULL, NULL);
            g_bSpeed   = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 615, 324, 113, 28, hwnd, (HMENU)IDC_SPEED_BTN, NULL, NULL);

            g_prog   = CreateWindowExW(0, PROGRESS_CLASSW, NULL, WS_CHILD | PBS_MARQUEE, 14, 360, 180, 18, hwnd, (HMENU)IDC_PROGRESS, NULL, NULL);
            g_status = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE, 14, 384, 714, 22, hwnd, (HMENU)IDC_STATUS, NULL, NULL);

            HWND ctrls[] = {g_combo, g_bRescan, g_bLang, g_bHide, g_bAbout, g_tree, g_bEject, g_bModeSel, g_bFmt, g_bLLFmt, g_bBackup, g_bSpeed, g_status};
            for (int k = 0; k < 13; k++) SendMessageW(ctrls[k], WM_SETFONT, (WPARAM)hf, TRUE);
            updateLanguageUI();
            setStatus(tr(L"Bereit — Nutzung auf eigenes Risiko. Doppelklick auf Laufwerk für Details.",
                         L"Ready — Use at your own risk. Double-click a drive for details."));
            break;
        }
        case WM_WORKER_DONE:
            setBusy(FALSE);
            scanBuses();
            refreshTree();
            setStatus(g_workerMsg);
            break;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDM_TRAY_SHOW) {
                Shell_NotifyIconW(NIM_DELETE, &nid);
                ShowWindow(hwnd, SW_SHOW);
                SetForegroundWindow(hwnd);
            } else if (id == IDM_TRAY_EXIT) {
                DestroyWindow(hwnd);
            } else if (id == IDC_CTRL_COMBO && HIWORD(wParam) == CBN_SELCHANGE) refreshTree();
            else if (id == IDC_RESCAN_BTN) {
                for (int i = 0; i < g_ctrlCount; i++) {
                    wchar_t p[32]; swprintf(p, 32, L"\\\\.\\Scsi%d:", g_ctrls[i].port);
                    HANDLE h = CreateFileW(p, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
                    if (h != INVALID_HANDLE_VALUE) {
                        DWORD r = 0; DeviceIoControl(h, IOCTL_SCSI_RESCAN_BUS, NULL, 0, NULL, 0, &r, NULL); CloseHandle(h);
                    }
                }
                scanBuses(); refreshTree();
                setStatus(tr(L"SCSI-Bus neu gescannt.", L"SCSI bus rescanned."));
            }
            else if (id == IDC_LANG_BTN) {
                g_en = !g_en;
                updateLanguageUI();
                setStatus(tr(L"Sprache auf Deutsch umgestellt.", L"Language switched to English."));
            }
            else if (id == IDC_HIDE_BTN) {
                ZeroMemory(&nid, sizeof(nid));
                nid.cbSize = sizeof(nid);
                nid.hWnd = hwnd;
                nid.uID = 1;
                nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_INFO;
                nid.uCallbackMessage = WM_TRAYICON;
                nid.hIcon = g_icon;
                wcscpy(nid.szTip, L"SCSI-Hasi Bus Manager");
                wcscpy(nid.szInfoTitle, L"SCSI-Hasi");
                wcscpy(nid.szInfo, tr(L"Fenster ausgeblendet — Klick auf das Hasen-Symbol (^ neben der Uhr) zum Öffnen.",
                                      L"Window hidden — click the bunny icon (^ next to the clock) to restore."));
                nid.dwInfoFlags = NIIF_INFO;
                Shell_NotifyIconW(NIM_ADD, &nid);
                ShowWindow(hwnd, SW_HIDE);
            }
            else if (id == IDC_ABOUT_BTN) {
                showAboutDialog();
            }
            else if (id == IDC_EJECT_BTN) {
                ScsiDevice* d = getSelectedDevice();
                if (!checkWritableTarget(d, TRUE)) break;
                dismountAndUnlockDisk(d);
                UCHAR cdb[6] = {0x1B, 0, 0, 0, 0x02, 0}, sense[32] = {0};
                BOOL ok = sendScsiCdbDev(d, cdb, 6, SCSI_IOCTL_DATA_UNSPECIFIED, NULL, 0, sense);
                setStatus(ok ? tr(L"Auswerfen / Spin-Down (0x1B) gesendet.", L"Eject / Spin-Down (0x1B) sent.")
                             : tr(L"Auswerfen / Spin-Down vom Gerät abgelehnt.", L"Eject / Spin-Down rejected by device."));
            }
            else if (id == IDC_MODESEL_BTN) {
                ScsiDevice* d = getSelectedDevice();
                if (!checkWritableTarget(d, TRUE)) break;
                dismountAndUnlockDisk(d);
                UCHAR param[12] = {0, 0, 0, 0, 0x0A, 0x06, 0, 0, 0, 0, 0, 0};
                UCHAR cdb[6] = {0x15, 0x11, 0, 0, 12, 0}, sense[32] = {0};
                BOOL ok = sendScsiCdbDev(d, cdb, 6, SCSI_IOCTL_DATA_OUT, param, 12, sense);
                wchar_t msg[128];
                swprintf(msg, 128, L"MODE SELECT (SWP=0): %s (SenseKey=0x%X ASC=0x%02X)", ok ? L"OK" : L"Rejected", sense[2] & 0x0F, sense[12]);
                setStatus(msg);
            }
            else if (id == IDC_FORMAT_BTN) {
                ScsiDevice* d = getSelectedDevice();
                if (!checkWritableTarget(d, FALSE)) break;
                openFormatDialog(d);
            }
            else if (id == IDC_LLFMT_BTN) {
                ScsiDevice* d = getSelectedDevice();
                if (!checkWritableTarget(d, FALSE)) break;
                int ch = MessageBoxW(hwnd,
                    tr(L"LOW-LEVEL-FORMAT (NUTZUNG AUF EIGENES RISIKO):\n\n"
                       L"JA = Kompletter Sektor-Zero-Fill (alle Sektoren mit 0x00 überschreiben)\n"
                       L"NEIN = Hardware SCSI FORMAT UNIT (CDB 0x04 im Laufwerkscontroller)",
                       L"LOW-LEVEL FORMAT (USE AT YOUR OWN RISK):\n\n"
                       L"YES = Full Sector Zero-Fill (overwrite all sectors with 0x00)\n"
                       L"NO = Hardware SCSI FORMAT UNIT (CDB 0x04 in drive controller)"),
                    L"Low-Level Format", MB_YESNOCANCEL | MB_ICONWARNING);
                if (ch == IDCANCEL) break;
                WorkerArgs* wa = (WorkerArgs*)calloc(1, sizeof(WorkerArgs));
                wa->mode = (ch == IDYES) ? 0 : 1;
                wa->dev = *d;
                setBusy(TRUE);
                setStatus(ch == IDYES ? tr(L"Schreibe Nullen (0x00) auf alle Sektoren...", L"Zero-filling all sectors (0x00)...")
                                      : tr(L"Sende Hardware SCSI FORMAT UNIT (0x04)...", L"Executing Hardware SCSI FORMAT UNIT (0x04)..."));
                CloseHandle(CreateThread(NULL, 0, workerThreadProc, wa, 0, NULL));
            }
            else if (id == IDC_BACKUP_BTN) {
                ScsiDevice* d = getSelectedDevice();
                if (!d || d->physDrive < 0) { setStatus(tr(L"Bitte Laufwerk auswählen.", L"Please select a drive.")); break; }
                wchar_t file[MAX_PATH] = L"SCSI_Backup.img";
                OPENFILENAMEW ofn = {sizeof(ofn)};
                ofn.hwndOwner = hwnd;
                ofn.lpstrFilter = L"Raw Disk Image (*.img)\0*.img\0All Files (*.*)\0*.*\0";
                ofn.lpstrFile = file;
                ofn.nMaxFile = MAX_PATH;
                ofn.Flags = OFN_OVERWRITEPROMPT;
                ofn.lpstrDefExt = L"img";
                if (GetSaveFileNameW(&ofn)) {
                    WorkerArgs* wa = (WorkerArgs*)calloc(1, sizeof(WorkerArgs));
                    wa->mode = 2;
                    wa->dev = *d;
                    wcscpy(wa->outPath, file);
                    setBusy(TRUE);
                    setStatus(tr(L"Erstelle 1:1 Image-Backup im Hintergrund...", L"Creating 1:1 raw image backup in background..."));
                    CloseHandle(CreateThread(NULL, 0, workerThreadProc, wa, 0, NULL));
                }
            }
            else if (id == IDC_SPEED_BTN) {
                ScsiDevice* d = getSelectedDevice();
                if (!d || d->physDrive < 0) { setStatus(tr(L"Bitte Laufwerk auswählen.", L"Please select a drive.")); break; }
                HANDLE h = CreateFileW(d->devNode, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
                if (h == INVALID_HANDLE_VALUE) { setStatus(L"Open PhysicalDrive failed"); break; }
                void* buf = VirtualAlloc(NULL, 1024 * 1024, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
                DWORD t0 = GetTickCount(), br = 0;
                ULONGLONG total = 0;
                for (int m = 0; m < 32; m++) {
                    if (!ReadFile(h, buf, 1024 * 1024, &br, NULL) || br == 0) break;
                    total += br;
                }
                DWORD dt = GetTickCount() - t0;
                if (dt == 0) dt = 1;
                double mbps = ((double)total / (1024.0 * 1024.0)) / ((double)dt / 1000.0);
                VirtualFree(buf, 0, MEM_RELEASE);
                CloseHandle(h);
                wchar_t msg[128];
                swprintf(msg, 128, tr(L"Lesegeschwindigkeit: %.2f MB/s (%llu MB)", L"Sequential Read Speed: %.2f MB/s (%llu MB)"), mbps, total / (1024 * 1024));
                setStatus(msg);
            }
            break;
        }
        case WM_NOTIFY: {
            LPNMHDR nm = (LPNMHDR)lParam;
            if (nm->idFrom == IDC_TREEVIEW && nm->code == NM_DBLCLK) inspectSelected();
            break;
        }
        case WM_TRAYICON:
            if (lParam == WM_LBUTTONDBLCLK || lParam == WM_LBUTTONUP) {
                Shell_NotifyIconW(NIM_DELETE, &nid);
                ShowWindow(hwnd, SW_SHOW);
                SetForegroundWindow(hwnd);
            } else if (lParam == WM_RBUTTONUP) {
                POINT pt; GetCursorPos(&pt);
                HMENU hm = CreatePopupMenu();
                AppendMenuW(hm, MF_STRING, IDM_TRAY_SHOW, tr(L"SCSI-Hasi öffnen", L"Open SCSI-Hasi"));
                AppendMenuW(hm, MF_STRING, IDM_TRAY_EXIT, tr(L"Beenden", L"Exit"));
                SetForegroundWindow(hwnd);
                TrackPopupMenu(hm, TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, NULL);
                DestroyMenu(hm);
            }
            break;
        case WM_DESTROY:
            Shell_NotifyIconW(NIM_DELETE, &nid);
            PostQuitMessage(0);
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_TREEVIEW_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&icc);
    g_icon = LoadIconW(hInst, MAKEINTRESOURCEW(1));

    WNDCLASSW wc = {0};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = g_icon;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"SCSIHasiWinClass";
    RegisterClassW(&wc);

    g_hwnd = CreateWindowW(L"SCSIHasiWinClass", L"SCSI-Hasi",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 750, 446, NULL, NULL, hInst, NULL);

    scanBuses();
    refreshTree();
    ShowWindow(g_hwnd, nShow);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
