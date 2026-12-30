#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <setupapi.h>
#include <winioctl.h>
#include <ntddscsi.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define IDC_HEADER_ICON 100
#define IDC_CTRL_COMBO 101
#define IDC_SETTINGS_BTN 102
#define IDC_LANG_DE_BTN 103
#define IDC_LANG_EN_BTN 104
#define IDC_TREEVIEW 105
#define IDC_MOUNT_BTN 106
#define IDC_UNMOUNT_BTN 107
#define IDC_EJECT_BTN      108
#define IDC_ABOUT_BTN 109
#define IDC_RESET_BTN 110
#define IDC_RESCAN_BTN 111
#define IDC_PART_BTN 112
#define IDC_FORMAT_BTN 113
#define IDC_LLFMT_BTN 114
#define IDC_BACKUP_BTN 115
#define IDC_RESTORE_BTN 116
#define IDC_SPEED_BTN 117
#define IDC_CANCEL_BTN 118
#define IDC_PROGRESS 119
#define IDC_STATUS 120

#define IDD_PART_SCHEME 201
#define IDD_PART_COUNT 202
#define IDD_PART_FS 203
#define IDD_PART_LABEL 204
#define IDD_PART_QUICK 205
#define IDD_PART_OK 206
#define IDD_PART_CANCEL 207

#define IDD_LL_ZERO 221
#define IDD_LL_CDB04 222
#define IDD_LL_SWP 223
#define IDD_LL_CONFIRM 224
#define IDD_LL_OK 225
#define IDD_LL_CANCEL 226

#define IDD_BK_STD 241
#define IDD_BK_RESCUE 242
#define IDD_BK_OK 243
#define IDD_BK_CANCEL 244

#define IDD_MAIL_ENABLE 261
#define IDD_MAIL_TO 262
#define IDD_MAIL_HOST 263
#define IDD_MAIL_PORT 264
#define IDD_MAIL_USER 265
#define IDD_MAIL_PASS 266
#define IDD_MAIL_TRAY 267
#define IDD_MAIL_TEST 268
#define IDD_MAIL_SAVE 269

#define IDD_ABOUT_BUNNY 281
#define IDD_ABOUT_DESC 282
#define IDD_ABOUT_GRENADE 283

#define IDM_TRAY_SHOW 401
#define IDM_TRAY_EXIT 402
#define WM_TRAYICON (WM_USER + 1)
#define WM_WORKER_DONE (WM_USER + 2)

typedef struct { int port; wchar_t hwName[128]; wchar_t name[160]; BOOL isSataOrSystem; } ScsiController;
typedef struct { int num; ULONGLONG offset; ULONGLONG length; wchar_t type[64]; wchar_t letter[8]; wchar_t volGuid[64]; } DiskPart;
typedef struct { int port, path, target, lun; wchar_t vendor[16]; wchar_t product[32]; wchar_t rev[16]; UCHAR devType; int physDrive; wchar_t devNode[64]; ULONGLONG sizeBytes; BOOL isSystemLocked; DiskPart parts[16]; int partCount; } ScsiDevice;
typedef struct { int mode; ScsiDevice dev; wchar_t filePath[MAX_PATH]; int schemeIdx; int partCount; int fsIdx; wchar_t volLabel[64]; BOOL quickFmt; } WorkerArgs;

static ScsiController g_ctrls[16]; static int g_ctrlCount = 0;
static ScsiDevice g_devs[64]; static int g_devCount = 0;
static BOOL g_en = FALSE, g_busy = FALSE; static volatile BOOL g_cancel = FALSE;
static wchar_t g_workerMsg[512];
static BOOL g_mailEnabled = FALSE, g_trayMode = FALSE;
static wchar_t g_mailTo[128] = L"", g_mailHost[128] = L"", g_mailPort[16] = L"587", g_mailUser[128] = L"", g_mailPass[128] = L"", g_iniPath[MAX_PATH] = L"";
static HWND g_hwnd, g_bHdrIcon, g_lblTitle, g_combo, g_tree, g_prog, g_status, g_bCancel;
static HWND g_bSettings, g_bLangDe, g_bLangEn, g_bRescan, g_bReset, g_bAbout;
static HWND g_bMount, g_bUnmount, g_bEject, g_bPart, g_bFmt, g_bLLFmt, g_bBackup, g_bRestore, g_bSpeed;
static HICON g_icon = NULL, g_iconBig = NULL, g_iconHeader = NULL;
static HFONT g_uiFont = NULL, g_titleFont = NULL, g_monoFont = NULL;
static NOTIFYICONDATAW nid;

static const wchar_t* tr(const wchar_t* de, const wchar_t* en) { return g_en ? en : de; }
static void setStatus(const wchar_t* txt) { SetWindowTextW(g_status, txt); }
static DWORD g_busyStart = 0;
static volatile BOOL g_spinnerActive = FALSE;
static void stopSpinner(void) { g_spinnerActive = FALSE; if (g_hwnd) KillTimer(g_hwnd, 42); if (g_prog) SendMessageW(g_prog, PBM_SETMARQUEE, FALSE, 0); } static wchar_t g_busyBase[160] = {0};
static void startSpinner(const wchar_t* baseMsg) { g_busyStart = GetTickCount(); wcscpy(g_busyBase, baseMsg); SendMessageW(g_prog, PBM_SETMARQUEE, TRUE, 30); g_spinnerActive = TRUE; SetTimer(g_hwnd, 42, 250, NULL); }
static void setBusy(BOOL busy, BOOL cancellable) {
    g_busy = busy; if (busy) g_cancel = FALSE;
    ShowWindow(g_prog, busy ? SW_SHOW : SW_HIDE);
    SendMessageW(g_prog, PBM_SETMARQUEE, busy ? TRUE : FALSE, 30); 
    EnableWindow(g_bCancel, busy && cancellable);
    HWND btns[] = {g_bRescan, g_bReset, g_bMount, g_bUnmount, g_bEject, g_bPart, g_bFmt, g_bLLFmt, g_bBackup, g_bRestore, g_bSpeed};
    for (int i = 0; i < 11; i++) EnableWindow(btns[i], !busy);
}
static const wchar_t* typeName(UCHAR t) {
    switch (t & 0x1F) {
        case 0x00: return tr(L"Festplatte / Disk", L"Disk Drive");
        case 0x01: return tr(L"Bandlaufwerk / Tape", L"Tape Drive");
        case 0x05: return L"CD-ROM / DVD"; case 0x06: return L"Scanner"; case 0x07: return L"Optical (MO)";
        default: return L"SCSI Dev";
    }
}
static void trimSpaces(wchar_t* s) { int len = (int)wcslen(s); while (len > 0 && (s[len - 1] == L" "[0] || s[len - 1] == 9)) s[--len] = 0; }

static void sendReportEmail(const wchar_t* subject, const wchar_t* body, BOOL showResultPopup) {
    if (!g_mailTo[0] || !g_mailHost[0]) {
        if (showResultPopup) MessageBoxW(g_hwnd, tr(L"Bitte Empfänger-Adresse und SMTP-Host eintragen.", L"Please enter recipient email and SMTP host."), L"E-Mail Test", MB_OK | MB_ICONWARNING);
        return;
    }
    wchar_t psPath[MAX_PATH]; GetTempPathW(MAX_PATH, psPath); wcscat(psPath, L"scsi_hasi_mail.ps1");
    FILE* f = _wfopen(psPath, L"wt, ccs=UTF-8"); if (!f) return;
    int portNum = _wtoi(g_mailPort); if (portNum <= 0) portNum = 587;
    const wchar_t* fromAddr = g_mailUser[0] ? g_mailUser : g_mailTo;
    fwprintf(f, L"$ErrorActionPreference = \x27Stop\x27\n$smtp = New-Object System.Net.Mail.SmtpClient(\x27%s\x27, %d)\n$smtp.EnableSsl = $true\n$smtp.Credentials = New-Object System.Net.NetworkCredential(\x27%s\x27, \x27%s\x27)\n$msg = New-Object System.Net.Mail.MailMessage(\x27%s\x27, \x27%s\x27, \x27%s\x27, \x27%s\x27)\n$smtp.Send($msg)\n", g_mailHost, portNum, fromAddr, g_mailPass, fromAddr, g_mailTo, subject, body);
    fclose(f);
    wchar_t args[MAX_PATH + 64]; swprintf(args, MAX_PATH + 64, L"-NoProfile -ExecutionPolicy Bypass -File \"%s\"", psPath);
    SHELLEXECUTEINFOW sei = {sizeof(sei)}; sei.fMask = SEE_MASK_NOCLOSEPROCESS; sei.lpFile = L"powershell.exe"; sei.lpParameters = args; sei.nShow = SW_HIDE;
    DWORD exitCode = 1;
    if (ShellExecuteExW(&sei) && sei.hProcess) { WaitForSingleObject(sei.hProcess, 25000); GetExitCodeProcess(sei.hProcess, &exitCode); CloseHandle(sei.hProcess); }
    DeleteFileW(psPath);
    if (showResultPopup) MessageBoxW(g_hwnd, exitCode == 0 ? tr(L"Test-E-Mail erfolgreich gesendet!", L"Test email sent successfully!") : tr(L"E-Mail-Versand fehlgeschlagen (SMTP-Daten prüfen).", L"Email sending failed (check SMTP settings)."), L"E-Mail Test", MB_OK | (exitCode == 0 ? MB_ICONINFORMATION : MB_ICONERROR));
}

static void notifyJobDone(const wchar_t* jobName, const wchar_t* devInfo, const wchar_t* resText, DWORD elapsedSec) {
    if (!g_mailEnabled || !g_mailTo[0] || !g_mailHost[0]) return;
    wchar_t hostName[64] = L"Windows-PC"; DWORD sz = 64; GetComputerNameW(hostName, &sz);
    wchar_t subj[256], body[512]; swprintf(subj, 256, L"[SCSI-Hasi] %s: %s", jobName, devInfo);
    swprintf(body, 512, L"SCSI-Hasi Report (%s) | Aufgabe: %s | Geraet: %s | Dauer: %lu s | Ergebnis: %s", hostName, jobName, devInfo, elapsedSec, resText);
    sendReportEmail(subj, body, FALSE);
}

static HANDLE openRawDiskWrite(ScsiDevice* d, HANDLE* lockedVols, int* lockedCount) {
    *lockedCount = 0;
    for (int p = 0; p < d->partCount; p++) {
        wchar_t targetVol[64] = {0};
        if (d->parts[p].letter[0]) swprintf(targetVol, 64, L"\\\\.\\%c:", d->parts[p].letter[0]);
        else if (d->parts[p].volGuid[0]) { wcscpy(targetVol, d->parts[p].volGuid); int l = (int)wcslen(targetVol); if (l > 0 && targetVol[l - 1] == L'\\') targetVol[l - 1] = 0; }
        if (targetVol[0]) {
            HANDLE hv = CreateFileW(targetVol, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (hv != INVALID_HANDLE_VALUE) { DWORD r = 0; DeviceIoControl(hv, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &r, NULL); DeviceIoControl(hv, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &r, NULL); if (*lockedCount < 16) lockedVols[(*lockedCount)++] = hv; else CloseHandle(hv); }
        }
    }
    if (!d->devNode[0]) return INVALID_HANDLE_VALUE;
    HANDLE hd = CreateFileW(d->devNode, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hd != INVALID_HANDLE_VALUE) { DWORD r = 0; DeviceIoControl(hd, FSCTL_ALLOW_EXTENDED_DASD_IO, NULL, 0, NULL, 0, &r, NULL); }
    return hd;
}

static void closeRawDiskWrite(HANDLE hd, HANDLE* lockedVols, int lockedCount) {
    if (hd != INVALID_HANDLE_VALUE) { DWORD r = 0; DeviceIoControl(hd, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &r, NULL); CloseHandle(hd); }
    for (int i = 0; i < lockedCount; i++) if (lockedVols[i] != INVALID_HANDLE_VALUE) CloseHandle(lockedVols[i]);
}
static void dismountAndUnlockDisk(ScsiDevice* d) { HANDLE lv[16]; int lc = 0; HANDLE hd = openRawDiskWrite(d, lv, &lc); closeRawDiskWrite(hd, lv, lc); }

static BOOL sendScsiCdbHandle(HANDLE h, ScsiDevice* d, UCHAR* cdb, UCHAR cdbLen, UCHAR dataIn, void* buf, ULONG bufLen, UCHAR* senseOut) {
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    struct { SCSI_PASS_THROUGH_DIRECT spt; ULONG filler; UCHAR sense[32]; } req; ZeroMemory(&req, sizeof(req));
    req.spt.Length = sizeof(SCSI_PASS_THROUGH_DIRECT); req.spt.PathId = (UCHAR)d->path; req.spt.TargetId = (UCHAR)d->target; req.spt.Lun = (UCHAR)d->lun;
    req.spt.CdbLength = cdbLen; req.spt.SenseInfoLength = sizeof(req.sense); req.spt.DataIn = dataIn; req.spt.DataTransferLength = bufLen;
    req.spt.TimeOutValue = (cdb[0] == 0x04) ? 1800 : 5; req.spt.DataBuffer = buf; req.spt.SenseInfoOffset = sizeof(SCSI_PASS_THROUGH_DIRECT) + sizeof(ULONG);
    memcpy(req.spt.Cdb, cdb, cdbLen); DWORD ret = 0;
    BOOL ok = DeviceIoControl(h, IOCTL_SCSI_PASS_THROUGH_DIRECT, &req, sizeof(req), &req, sizeof(req), &ret, NULL);
    if (senseOut) memcpy(senseOut, req.sense, 32); return ok && (req.spt.ScsiStatus == 0);
}

static BOOL sendScsiCdbDev(ScsiDevice* d, UCHAR* cdb, UCHAR cdbLen, UCHAR dataIn, void* buf, ULONG bufLen, UCHAR* senseOut) {
    HANDLE h = d->devNode[0] ? CreateFileW(d->devNode, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) { wchar_t pp[32]; swprintf(pp, 32, L"\\\\.\\Scsi%d:", d->port); h = CreateFileW(pp, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL); }
    if (h == INVALID_HANDLE_VALUE) return FALSE; BOOL ok = sendScsiCdbHandle(h, d, cdb, cdbLen, dataIn, buf, bufLen, senseOut); CloseHandle(h); return ok;
}

static void resolveControllerNames(void) {
    GUID scsiGuid = {0x4D36E97B, 0xE325, 0x11CE, {0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18}};
    HDEVINFO hDevInfo = SetupDiGetClassDevsW(&scsiGuid, NULL, NULL, DIGCF_PRESENT);
    if (hDevInfo == INVALID_HANDLE_VALUE) return;
    wchar_t scsiAdapters[16][128]; int scsiAdapterCount = 0;
    SP_DEVINFO_DATA devData = {sizeof(SP_DEVINFO_DATA)};
    for (DWORD i = 0; SetupDiEnumDeviceInfo(hDevInfo, i, &devData); i++) {
        wchar_t desc[128] = {0};
        SetupDiGetDeviceRegistryPropertyW(hDevInfo, &devData, SPDRP_DEVICEDESC, NULL, (PBYTE)desc, sizeof(desc), NULL);
        if (desc[0] == 0) continue;
        if (wcsstr(desc, L"Speicher") || wcsstr(desc, L"Storage Spaces") || wcsstr(desc, L"iSCSI") || wcsstr(desc, L"Microsoft")) continue;
        BOOL isSata = (wcsstr(desc, L"SATA") || wcsstr(desc, L"AHCI") || wcsstr(desc, L"NVMe") || wcsstr(desc, L"IDE"));
        if (isSata) { for (int c = 0; c < g_ctrlCount; c++) if (g_ctrls[c].port == 0) g_ctrls[c].isSataOrSystem = TRUE; }
        else if (scsiAdapterCount < 16) wcscpy(scsiAdapters[scsiAdapterCount++], desc);
    }
    SetupDiDestroyDeviceInfoList(hDevInfo);
    int aIdx = 0;
    for (int c = 0; c < g_ctrlCount; c++) {
        if (!g_ctrls[c].isSataOrSystem && aIdx < scsiAdapterCount) {
            wcscpy(g_ctrls[c].hwName, scsiAdapters[aIdx]);
            swprintf(g_ctrls[c].name, 160, L"Channel %d — %s (\\\\.\\Scsi%d:)", aIdx, scsiAdapters[aIdx], g_ctrls[c].port);
            aIdx++;
        }
    }
}

static void mapDriveLettersAndGuids(void) {
    wchar_t volName[MAX_PATH]; HANDLE hf = FindFirstVolumeW(volName, MAX_PATH);
    if (hf == INVALID_HANDLE_VALUE) return;
    do {
        wchar_t cleanVol[MAX_PATH]; wcscpy(cleanVol, volName);
        int len = (int)wcslen(cleanVol); if (len > 0 && cleanVol[len - 1] == L'\\') cleanVol[len - 1] = 0;
        HANDLE hv = CreateFileW(cleanVol, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (hv != INVALID_HANDLE_VALUE) {
            VOLUME_DISK_EXTENTS ext = {0}; DWORD ret = 0;
            if (DeviceIoControl(hv, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, &ext, sizeof(ext), &ret, NULL) && ext.NumberOfDiskExtents > 0) {
                DWORD diskNum = ext.Extents[0].DiskNumber; ULONGLONG startOff = ext.Extents[0].StartingOffset.QuadPart;
                wchar_t paths[128] = {0}; DWORD pathLen = 0; GetVolumePathNamesForVolumeNameW(volName, paths, 128, &pathLen);
                for (int i = 0; i < g_devCount; i++) {
                    if (g_devs[i].physDrive == (int)diskNum) {
                        if (paths[0] == L'C' || paths[0] == L'c') g_devs[i].isSystemLocked = TRUE;
                        for (int p = 0; p < g_devs[i].partCount; p++) {
                            if (g_devs[i].parts[p].offset == startOff) {
                                wcscpy(g_devs[i].parts[p].volGuid, volName);
                                if (paths[0] >= L'A' && paths[0] <= L'Z') swprintf(g_devs[i].parts[p].letter, 8, L"%c:\\", paths[0]);
                            }
                        }
                    }
                }
            }
            CloseHandle(hv);
        }
    } while (FindNextVolumeW(hf, volName, MAX_PATH));
    FindVolumeClose(hf);
}

static void mapPhysicalDrives(void) {
    for (int d = 0; d < 32; d++) {
        wchar_t path[64]; swprintf(path, 64, L"\\\\.\\PhysicalDrive%d", d);
        HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;
        SCSI_ADDRESS addr; DWORD ret = 0;
        if (DeviceIoControl(h, IOCTL_SCSI_GET_ADDRESS, NULL, 0, &addr, sizeof(addr), &ret, NULL)) {
            GET_LENGTH_INFORMATION lenInfo = {0}; DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &lenInfo, sizeof(lenInfo), &ret, NULL);
            BYTE layoutBuf[8192] = {0}; BOOL hasLayout = DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, layoutBuf, sizeof(layoutBuf), &ret, NULL);
            for (int i = 0; i < g_devCount; i++) {
                if (g_devs[i].port == addr.PortNumber && g_devs[i].path == addr.PathId && g_devs[i].target == addr.TargetId && g_devs[i].lun == addr.Lun) {
                    g_devs[i].physDrive = d; swprintf(g_devs[i].devNode, 64, L"\\\\.\\PhysicalDrive%d", d); g_devs[i].sizeBytes = lenInfo.Length.QuadPart;
                    if (d == 0) g_devs[i].isSystemLocked = TRUE;
                    if (hasLayout) {
                        PDRIVE_LAYOUT_INFORMATION_EX lay = (PDRIVE_LAYOUT_INFORMATION_EX)layoutBuf;
                        for (DWORD p = 0; p < lay->PartitionCount && g_devs[i].partCount < 16; p++) {
                            PARTITION_INFORMATION_EX* pi = &lay->PartitionEntry[p];
                            if (pi->PartitionLength.QuadPart == 0) continue;
                            DiskPart* dp = &g_devs[i].parts[g_devs[i].partCount++];
                            dp->num = pi->PartitionNumber; dp->offset = pi->StartingOffset.QuadPart; dp->length = pi->PartitionLength.QuadPart;
                            if (lay->PartitionStyle == PARTITION_STYLE_GPT) wcscpy(dp->type, pi->Gpt.Name[0] ? pi->Gpt.Name : L"GPT Partition");
                            else swprintf(dp->type, 64, L"MBR 0x%02X", pi->Mbr.PartitionType);
                        }
                    }
                }
            }
        }
        CloseHandle(h);
    }
    mapDriveLettersAndGuids();
}

static void scanBuses(void) {
    int prevPort = -1; int prevSel = (int)SendMessageW(g_combo, CB_GETCURSEL, 0, 0);
    if (prevSel >= 0 && prevSel < g_ctrlCount) prevPort = g_ctrls[prevSel].port;
    g_ctrlCount = 0; g_devCount = 0; SendMessageW(g_combo, CB_RESETCONTENT, 0, 0);
    for (int p = 0; p < 16; p++) {
        wchar_t scsiPath[32]; swprintf(scsiPath, 32, L"\\\\.\\Scsi%d:", p);
        HANDLE h = CreateFileW(scsiPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;
        g_ctrls[g_ctrlCount].port = p;
        swprintf(g_ctrls[g_ctrlCount].hwName, 128, L"SCSI Host Adapter (Port %d)", p);
        swprintf(g_ctrls[g_ctrlCount].name, 160, L"SCSI Port %d (\\\\.\\Scsi%d:)", p, p);
        g_ctrls[g_ctrlCount].isSataOrSystem = (p == 0);
        g_ctrlCount++;
        BYTE buf[16384] = {0}; DWORD ret = 0;
        if (DeviceIoControl(h, IOCTL_SCSI_GET_INQUIRY_DATA, NULL, 0, buf, sizeof(buf), &ret, NULL)) {
            PSCSI_ADAPTER_BUS_INFO adapterInfo = (PSCSI_ADAPTER_BUS_INFO)buf;
            for (UCHAR b = 0; b < adapterInfo->NumberOfBuses; b++) {
                ULONG offset = adapterInfo->BusData[b].InquiryDataOffset;
                while (offset != 0 && offset < ret && g_devCount < 64) {
                    PSCSI_INQUIRY_DATA inq = (PSCSI_INQUIRY_DATA)(buf + offset);
                    ScsiDevice* dev = &g_devs[g_devCount++]; ZeroMemory(dev, sizeof(ScsiDevice));
                    dev->port = p; dev->path = inq->PathId; dev->target = inq->TargetId; dev->lun = inq->Lun;
                    dev->physDrive = -1; dev->isSystemLocked = (p == 0); dev->devType = inq->InquiryData[0] & 0x1F;
                    MultiByteToWideChar(CP_ACP, 0, (char*)&inq->InquiryData[8], 8, dev->vendor, 15);
                    MultiByteToWideChar(CP_ACP, 0, (char*)&inq->InquiryData[16], 16, dev->product, 31);
                    MultiByteToWideChar(CP_ACP, 0, (char*)&inq->InquiryData[32], 4, dev->rev, 15);
                    trimSpaces(dev->vendor); trimSpaces(dev->product); trimSpaces(dev->rev);
                    offset = inq->NextInquiryDataOffset;
                }
            }
        }
        CloseHandle(h);
    }
    resolveControllerNames(); mapPhysicalDrives();
    int writeIdx = 0;
    for (int c = 0; c < g_ctrlCount; c++) { if (!g_ctrls[c].isSataOrSystem) g_ctrls[writeIdx++] = g_ctrls[c]; }
    g_ctrlCount = writeIdx;
    int selIdx = 0;
    for (int c = 0; c < g_ctrlCount; c++) { SendMessageW(g_combo, CB_ADDSTRING, 0, (LPARAM)g_ctrls[c].name); if (g_ctrls[c].port == prevPort) selIdx = c; }
    if (g_ctrlCount > 0) SendMessageW(g_combo, CB_SETCURSEL, selIdx, 0);
}

static void refreshTree(void) {
    TreeView_DeleteAllItems(g_tree);
    int idx = (int)SendMessageW(g_combo, CB_GETCURSEL, 0, 0);
    if (idx < 0 || idx >= g_ctrlCount) return;
    int selPort = g_ctrls[idx].port;
    for (int tid = 0; tid < 16; tid++) {
        int found = -1;
        for (int i = 0; i < g_devCount; i++) if (g_devs[i].port == selPort && g_devs[i].target == tid) { found = i; break; }
        wchar_t label[320];
        if (found >= 0) {
            ScsiDevice* d = &g_devs[found]; wchar_t idCol[12], sizeCol[48];
            if (d->lun == 0) swprintf(idCol, 12, L"%d", d->target); else swprintf(idCol, 12, L"%d:%d", d->target, d->lun);
            if (d->physDrive >= 0) swprintf(sizeCol, 48, L"PhysicalDrive%d (%.2f GB)", d->physDrive, (double)d->sizeBytes / 1e9); else wcscpy(sizeCol, L"—");
            swprintf(label, 320, L"%-5s  %-10s  %-22s  %-6s  %-19s  %s", idCol, d->vendor, d->product, d->rev[0] ? d->rev : L"—", typeName(d->devType), sizeCol);
            TVINSERTSTRUCTW tvi = {0}; tvi.hParent = TVI_ROOT; tvi.hInsertAfter = TVI_LAST; tvi.item.mask = TVIF_TEXT | TVIF_PARAM; tvi.item.pszText = label; tvi.item.lParam = (found << 8) | 0xFF;
            HTREEITEM hRoot = TreeView_InsertItem(g_tree, &tvi);
            for (int p = 0; p < d->partCount; p++) {
                wchar_t pLabel[280], pId[16], pTitle[40], pSize[48]; BOOL mtd = (d->parts[p].letter[0] != 0);
                swprintf(pId, 16, L"↳ Part%d", d->parts[p].num);
                swprintf(pTitle, 40, L"%s %s", mtd ? L"●" : L"○", mtd ? d->parts[p].letter : tr(L"(Nicht gemountet)", L"(Unmounted)"));
                swprintf(pSize, 48, L"%.2f GB", (double)d->parts[p].length / 1e9);
                swprintf(pLabel, 280, L"%-8s  %-12s  %-22s  %-6s  %-16s  %s", pId, d->parts[p].type, pTitle, L"", tr(L"Partition", L"Partition"), pSize);
                TVINSERTSTRUCTW tvp = {0}; tvp.hParent = hRoot; tvp.hInsertAfter = TVI_LAST; tvp.item.mask = TVIF_TEXT | TVIF_PARAM; tvp.item.pszText = pLabel; tvp.item.lParam = (found << 8) | (p & 0xFF);
                TreeView_InsertItem(g_tree, &tvp);
            }
            TreeView_Expand(g_tree, hRoot, TVE_EXPAND);
        } else if (tid == 7) {
            swprintf(label, 320, L"%-5s  %-10s  %-22s  %-6s  %-19s  %s", L"7", L"HOST", g_ctrls[idx].hwName, L"", L"Initiator", L"—");
            TVINSERTSTRUCTW tvi = {0}; tvi.hParent = TVI_ROOT; tvi.hInsertAfter = TVI_LAST; tvi.item.mask = TVIF_TEXT | TVIF_PARAM; tvi.item.pszText = label; tvi.item.lParam = -1;
            TreeView_InsertItem(g_tree, &tvi);
        } else {
            wchar_t idCol[12]; swprintf(idCol, 12, L"%d", tid); swprintf(label, 320, L"%-5s  %-10s  %s", idCol, L"—", tr(L"Kein Gerät", L"No Device"));
            TVINSERTSTRUCTW tvi = {0}; tvi.hParent = TVI_ROOT; tvi.hInsertAfter = TVI_LAST; tvi.item.mask = TVIF_TEXT | TVIF_PARAM; tvi.item.pszText = label; tvi.item.lParam = -1;
            TreeView_InsertItem(g_tree, &tvi);
        }
    }
}
static int g_selPartIdx = -1;
static ScsiDevice* getSelectedDevice(void) {
    g_selPartIdx = -1;
    HTREEITEM hSel = TreeView_GetSelection(g_tree); if (!hSel) return NULL;
    TVITEMW tvi = {0}; tvi.mask = TVIF_PARAM; tvi.hItem = hSel;
    if (TreeView_GetItem(g_tree, &tvi) && tvi.lParam >= 0) {
        int di = (int)(tvi.lParam >> 8), pi = (int)(tvi.lParam & 0xFF);
        if (di >= 0 && di < g_devCount) { g_selPartIdx = (pi == 0xFF) ? -1 : pi; return &g_devs[di]; }
    }
    return NULL;
}
static BOOL checkWritableTarget(ScsiDevice* d, BOOL allowRawTarget) {
    if (!d || (!allowRawTarget && d->physDrive < 0)) { setStatus(tr(L"Bitte zuerst ein SCSI-Laufwerk im Baum auswählen.", L"Please select a SCSI drive in the tree first.")); return FALSE; }
    if (d->isSystemLocked) { MessageBoxW(g_hwnd, tr(L"SICHERHEITSSPERRE:\nDieses Laufwerk gehört zum System-Bus (oder enthält C:\\) und ist gesperrt!", L"SAFETY LOCK:\nThis drive belongs to the system bus (or contains C:\\) and is locked!"), L"SCSI-Hasi Safety Lock", MB_OK | MB_ICONSTOP); return FALSE; }
    return TRUE;
}

static void inspectSelected(void) {
    ScsiDevice* d = getSelectedDevice(); if (!d) return;
    wchar_t serialStr[64] = L"—", smartHealth[96] = L"—", tempStr[64] = L"—", cycStr[64] = L"—", pohStr[64] = L"—", glistStr[64] = L"—";
    UCHAR cdbVpd[6] = {0x12, 0x01, 0x80, 0x00, 64, 0x00}, vpd[64] = {0};
    if (sendScsiCdbDev(d, cdbVpd, 6, SCSI_IOCTL_DATA_IN, vpd, 64, NULL) && vpd[1] == 0x80 && vpd[3] > 0) {
        int slen = vpd[3] > 48 ? 48 : vpd[3]; MultiByteToWideChar(CP_ACP, 0, (char*)&vpd[4], slen, serialStr, 63); trimSpaces(serialStr);
    }
    UCHAR ms[16] = {0}, cdbMs[6] = {0x1A, 0x00, 0x3F, 0x00, 16, 0x00}; BOOL wp = FALSE;
    if (sendScsiCdbDev(d, cdbMs, 6, SCSI_IOCTL_DATA_IN, ms, 16, NULL)) wp = (ms[2] & 0x80) != 0;
    UCHAR cdbReq[6] = {0x03, 0x00, 0x00, 0x00, 18, 0x00}, sdata[18] = {0};
    if (sendScsiCdbDev(d, cdbReq, 6, SCSI_IOCTL_DATA_IN, sdata, 18, NULL)) {
        UCHAR sk = sdata[2] & 0x0F, asc = sdata[12], ascq = sdata[13];
        if (sk == 0 && asc == 0) wcscpy(smartHealth, tr(L"OK (Keine Fehler)", L"OK (No errors)"));
        else swprintf(smartHealth, 96, L"Sense 0x%X / ASC 0x%02X / ASCQ 0x%02X", sk, asc, ascq);
    }
    UCHAR cdbTemp[10] = {0x4D, 0x00, 0x4D, 0x00, 0, 0, 0, 0, 32, 0}, tdata[32] = {0};
    if (sendScsiCdbDev(d, cdbTemp, 10, SCSI_IOCTL_DATA_IN, tdata, 32, NULL) && tdata[9] > 0 && tdata[9] < 120) swprintf(tempStr, 64, L"%u °C", tdata[9]);
    UCHAR cdbCyc[10] = {0x4D, 0x00, 0x4E, 0x00, 0, 0, 0, 0, 32, 0}, cdata[32] = {0};
    if (sendScsiCdbDev(d, cdbCyc, 10, SCSI_IOCTL_DATA_IN, cdata, 32, NULL) && cdata[7] >= 4) { ULONG cyc = ((ULONG)cdata[8]<<24)|((ULONG)cdata[9]<<16)|((ULONG)cdata[10]<<8)|cdata[11]; if (cyc < 10000000) swprintf(cycStr, 64, L"%lu", cyc); }
    UCHAR cdbPoh[10] = {0x4D, 0x00, 0x55, 0x00, 0, 0, 0, 0, 24, 0}, pdata[24] = {0};
    if (sendScsiCdbDev(d, cdbPoh, 10, SCSI_IOCTL_DATA_IN, pdata, 24, NULL)) { ULONG pom = ((ULONG)pdata[12]<<24)|((ULONG)pdata[13]<<16)|((ULONG)pdata[14]<<8)|pdata[15]; if (pom > 0 && pom < 50000000) swprintf(pohStr, 64, L"%lu h (%lu min)", pom/60, pom); }
    UCHAR cdbDef[10] = {0x37, 0x00, 0x0C, 0, 0, 0, 0, 0, 16, 0}, ddata[16] = {0};
    if (sendScsiCdbDev(d, cdbDef, 10, SCSI_IOCTL_DATA_IN, ddata, 16, NULL)) swprintf(glistStr, 64, L"%lu %s", (ULONG)((((ULONG)ddata[2]<<8)|ddata[3])/4), tr(L"Sektoren", L"sectors"));
    wchar_t title[128], info[1152];
    swprintf(title, 128, L"%s %s (ID %d)", d->vendor, d->product, d->target);
    swprintf(info, 1152, tr(L"Hersteller: %s\nModell: %s\nRevision: %s\nSeriennummer (VPD 0x80): %s\nTyp: %s\nWindows-Gerät: %s\nBeschreibbar: %s\nKapazität: %.2f GB (%llu Bytes)\n\n── SCSI S.M.A.R.T. & Diagnose ──\nS.M.A.R.T. Status: %s\nTemperatur: %s\nStart/Stop-Zyklen: %s\nBetriebszeit: %s\nG-List (Grown Defects): %s", L"Vendor: %s\nModel: %s\nRevision: %s\nSerial Number (VPD 0x80): %s\nType: %s\nWindows Device: %s\nWritable: %s\nCapacity: %.2f GB (%llu Bytes)\n\n── SCSI S.M.A.R.T. & Diagnostics ──\nS.M.A.R.T. Status: %s\nTemperature: %s\nStart/Stop Cycles: %s\nPower-On Time: %s\nG-List (Grown Defects): %s"),
        d->vendor, d->product, d->rev[0]?d->rev:L"—", serialStr[0]?serialStr:L"—", typeName(d->devType), d->devNode[0]?d->devNode:L"Raw Target", wp?tr(L"Nein (Schreibgeschützt)",L"No (Write-Protected)"):tr(L"Ja (Beschreibbar)",L"Yes (Writable)"), (double)d->sizeBytes/1e9, d->sizeBytes, smartHealth, tempStr, cycStr, pohStr, glistStr);
    MessageBoxW(g_hwnd, info, title, MB_OK | MB_ICONINFORMATION);
}

static BOOL unmountDeviceVolumes(ScsiDevice* d, int onlyPartIdx);
static void setDiskOffline(int physDrive, BOOL offline);
static DWORD WINAPI workerThreadProc(LPVOID lp) {
    WorkerArgs* wa = (WorkerArgs*)lp; DWORD t0 = GetTickCount();
    if (wa->mode == 0) {
        HANDLE lv[16]; int lc = 0; HANDLE h = openRawDiskWrite(&wa->dev, lv, &lc);
        if (h == INVALID_HANDLE_VALUE) swprintf(g_workerMsg, 512, tr(L"Zero-Fill: Laufwerk konnte nicht geöffnet werden (Fehler %lu).", L"Zero-Fill: Failed to open drive (Error %lu)."), GetLastError());
        else {
            BYTE* zero = (BYTE*)calloc(1, 1024*1024); DWORD bw = 0; ULONGLONG tot = 0; int lp2 = -1;
            while (!g_cancel && WriteFile(h, zero, 1024*1024, &bw, NULL) && bw > 0) {
                tot += bw;
                if (wa->dev.sizeBytes > 0) { int pct = (int)((tot*100ULL)/wa->dev.sizeBytes); if (pct>100) pct=100; if (pct!=lp2) { lp2=pct; wchar_t pm[160]; swprintf(pm, 160, L"Zero-Fill (0x00) — %d%% (%llu / %llu MB)", pct, tot/1000000ULL, wa->dev.sizeBytes/1000000ULL); setStatus(pm); } }
            }
            free(zero); closeRawDiskWrite(h, lv, lc);
            if (g_cancel) wcscpy(g_workerMsg, tr(L"Zero-Fill abgebrochen.", L"Zero-Fill aborted."));
            else { wcscpy(g_workerMsg, tr(L"Low-Level Zero-Fill abgeschlossen (100%).", L"Low-Level Zero-Fill completed (100%).")); notifyJobDone(L"Zero-Fill (0x00)", wa->dev.product, g_workerMsg, (GetTickCount()-t0)/1000); }
        }
    } else if (wa->mode == 1) {
        dismountAndUnlockDisk(&wa->dev);
        unmountDeviceVolumes(&wa->dev, -1);
        setDiskOffline(wa->dev.physDrive, FALSE);
        Sleep(300);
        HANDLE hp = INVALID_HANDLE_VALUE;
        if (wa->dev.devNode[0]) {
            hp = CreateFileW(wa->dev.devNode, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        }
        if (hp == INVALID_HANDLE_VALUE) {
            wchar_t pp[32]; swprintf(pp, 32, L"\\\\.\\Scsi%d:", wa->dev.port);
            hp = CreateFileW(pp, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        }
        UCHAR cdb[6] = {0x04, 0x12, 0, 0, 0, 0}, sense[32] = {0}, paramHdr[4] = {0, 0, 0, 0};
        BOOL ok = FALSE;
        DWORD winErr = 0;
        if (hp != INVALID_HANDLE_VALUE) {
            UCHAR startCdb[6] = {0x1B, 0, 0, 0, 1, 0}, sTmp[32] = {0};
            sendScsiCdbHandle(hp, &wa->dev, startCdb, 6, SCSI_IOCTL_DATA_UNSPECIFIED, NULL, 0, sTmp);
            Sleep(1500);
            UCHAR tur[6] = {0x00, 0, 0, 0, 0, 0};
            sendScsiCdbHandle(hp, &wa->dev, tur, 6, SCSI_IOCTL_DATA_UNSPECIFIED, NULL, 0, sTmp);
            ok = sendScsiCdbHandle(hp, &wa->dev, cdb, 6, SCSI_IOCTL_DATA_OUT, paramHdr, 4, sense);
            if (!ok) {
                winErr = GetLastError();
                memset(sense, 0, 32);
                cdb[1] = 0x02;
                ok = sendScsiCdbHandle(hp, &wa->dev, cdb, 6, SCSI_IOCTL_DATA_UNSPECIFIED, NULL, 0, sense);
                if (!ok) winErr = GetLastError();
            }
            if (!ok) {
                memset(sense, 0, 32);
                cdb[1] = 0x10;
                ok = sendScsiCdbHandle(hp, &wa->dev, cdb, 6, SCSI_IOCTL_DATA_OUT, paramHdr, 4, sense);
                if (!ok) winErr = GetLastError();
            }
            if (ok && (cdb[1] & 0x02)) {
                for (int t = 0; t < 3600; t++) {
                    Sleep(1500);
                    UCHAR req[6] = {0x03, 0, 0, 0, 32, 0}, sb[32] = {0};
                    if (!sendScsiCdbHandle(hp, &wa->dev, req, 6, SCSI_IOCTL_DATA_IN, sb, 32, NULL)) break;
                    UCHAR sk = sb[2] & 0x0F;
                    if (sk == 0x02 && sb[12] == 0x04 && sb[13] == 0x04) {
                        int pct = (((int)sb[16] << 8) | (int)sb[17]) * 100 / 65535;
                        if (pct > 100) pct = 100;
                        swprintf(g_busyBase, 160, tr(L"SCSI FORMAT UNIT (0x04): %d%%...", L"SCSI FORMAT UNIT (0x04): %d%%..."), pct);
                        continue;
                    }
                    if (sk == 0x00) break;
                }
            }
            CloseHandle(hp);
        } else {
            winErr = GetLastError();
        }
        if (ok) {
            if (wa->dev.devNode[0]) {
                HANDLE hDel = CreateFileW(wa->dev.devNode, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
                if (hDel != INVALID_HANDLE_VALUE) {
                    DWORD rDel = 0;
                    DeviceIoControl(hDel, IOCTL_DISK_DELETE_DRIVE_LAYOUT, NULL, 0, NULL, 0, &rDel, NULL);
                    DeviceIoControl(hDel, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &rDel, NULL);
                    CloseHandle(hDel);
                }
            }
            DWORD dur = (GetTickCount() - t0) / 1000;
            swprintf(g_workerMsg, 512, tr(L"SCSI FORMAT UNIT (0x04): 100%% — erfolgreich beendet (%lu:%02lu).", L"SCSI FORMAT UNIT (0x04): 100%% — finished successfully (%lu:%02lu)."), dur / 60, dur % 60);
            notifyJobDone(L"SCSI FORMAT UNIT (0x04)", wa->dev.product, g_workerMsg, dur);
        } else {
            swprintf(g_workerMsg, 512, L"SCSI FORMAT UNIT (0x04): Rejected (WinErr=%lu SenseKey=0x%X ASC=0x%02X)", winErr, sense[2]&0x0F, sense[12]);
        }
    } else if (wa->mode == 2 || wa->mode == 3) {
        HANDLE hIn = CreateFileW(wa->dev.devNode, GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        HANDLE hOut = CreateFileW(wa->filePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hIn != INVALID_HANDLE_VALUE && hOut != INVALID_HANDLE_VALUE) {
            BYTE* buf = (BYTE*)malloc(1024*1024); DWORD br = 0, bw = 0; ULONGLONG tot = 0; int lp2 = -1;
            while (!g_cancel && ReadFile(hIn, buf, 1024*1024, &br, NULL) && br > 0) {
                WriteFile(hOut, buf, br, &bw, NULL); tot += br;
                if (wa->dev.sizeBytes > 0) { int pct = (int)((tot*100ULL)/wa->dev.sizeBytes); if (pct!=lp2) { lp2=pct; wchar_t pm[160]; swprintf(pm, 160, L"Backup .img — %d%% (%llu / %llu MB)", pct, tot/1000000ULL, wa->dev.sizeBytes/1000000ULL); setStatus(pm); } }
            }
            free(buf);
            if (g_cancel) wcscpy(g_workerMsg, tr(L"Backup abgebrochen.", L"Backup aborted."));
            else { wcscpy(g_workerMsg, tr(L"Image-Backup abgeschlossen (100%).", L"Image backup completed (100%).")); notifyJobDone(L"Backup .img", wa->dev.product, g_workerMsg, (GetTickCount()-t0)/1000); }
        } else wcscpy(g_workerMsg, tr(L"Backup-Datei konnte nicht geöffnet werden.", L"Could not open backup file."));
        if (hIn != INVALID_HANDLE_VALUE) CloseHandle(hIn);
        if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
    }

    else if (wa->mode == 4) {
        HANDLE lv[16]; int lc = 0; HANDLE hOut = openRawDiskWrite(&wa->dev, lv, &lc);
        HANDLE hIn = CreateFileW(wa->filePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (hIn != INVALID_HANDLE_VALUE && hOut != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER fsz = {0}; GetFileSizeEx(hIn, &fsz); BYTE* buf = (BYTE*)calloc(1, 1024*1024); DWORD br = 0, bw = 0; ULONGLONG tot = 0; int lp2 = -1;
            while (!g_cancel && ReadFile(hIn, buf, 1024*1024, &br, NULL) && br > 0) {
                DWORD al = (br + 511) & ~511; if (al > br) memset(buf + br, 0, al - br);
                if (!WriteFile(hOut, buf, al, &bw, NULL) || bw == 0) break;
                tot += br; if (fsz.QuadPart > 0) { int pct = (int)((tot*100ULL)/(ULONGLONG)fsz.QuadPart); if (pct!=lp2) { lp2=pct; wchar_t pm[160]; swprintf(pm, 160, L"Restore .img/.hda — %d%%", pct); setStatus(pm); } }
            }
            free(buf);
            if (g_cancel) wcscpy(g_workerMsg, tr(L"Restore abgebrochen.", L"Restore aborted."));
            else { wcscpy(g_workerMsg, tr(L"1:1 Restore abgeschlossen (100%).", L"1:1 Restore completed (100%).")); notifyJobDone(L"Restore .img/.hda", wa->dev.product, g_workerMsg, (GetTickCount()-t0)/1000); }
        } else wcscpy(g_workerMsg, tr(L"Restore: Datei/Laufwerk konnte nicht geöffnet werden.", L"Restore: Could not open file/drive."));
        if (hIn != INVALID_HANDLE_VALUE) CloseHandle(hIn);
        closeRawDiskWrite(hOut, lv, lc);
    } else if (wa->mode == 5) {
        dismountAndUnlockDisk(&wa->dev);
        const wchar_t* fsNames[] = {L"exfat", L"ntfs", L"fat32", L"refs"}; const wchar_t* fs = fsNames[wa->fsIdx % 4];
        wchar_t sp[MAX_PATH]; GetTempPathW(MAX_PATH, sp); wcscat(sp, L"scsi_hasi_dp.txt");
        FILE* f = _wfopen(sp, L"wt");
        if (f) {
            if (wa->schemeIdx < 0) {
                fwprintf(f, L"select disk %d\nselect partition %d\nformat fs=%s label=\"%s\" %s\nassign\n", wa->dev.physDrive, wa->partCount, fs, wa->volLabel[0]?wa->volLabel:L"SCSI_PART", wa->quickFmt?L"quick":L"");
            } else {
                fwprintf(f, L"select disk %d\nonline disk noerr\nattributes disk clear readonly noerr\nclean\nrescan\nselect disk %d\n%s", wa->dev.physDrive, wa->dev.physDrive, wa->schemeIdx == 0 ? L"convert mbr\n" : L"convert gpt\n");
            ULONGLONG tmb = max(10ULL, wa->dev.sizeBytes / (1024ULL*1024ULL));
            if (wa->partCount <= 1) fwprintf(f, L"create partition primary\nformat fs=%s label=\"%s\" %s\nassign\n", fs, wa->volLabel[0]?wa->volLabel:L"SCSI_DISK", wa->quickFmt?L"quick":L"");
            else {
                ULONGLONG pmb = tmb / (ULONGLONG)wa->partCount;
                for (int idx = 0; idx < wa->partCount; idx++) {
                    if (idx < wa->partCount - 1) fwprintf(f, L"create partition primary size=%llu\n", pmb); else fwprintf(f, L"create partition primary\n");
                    fwprintf(f, L"format fs=%s label=\"%s_%d\" %s\nassign\n", fs, wa->volLabel[0]?wa->volLabel:L"SCSI_DISK", idx+1, wa->quickFmt?L"quick":L"");
                }
            }
            }
            fclose(f);
            wchar_t cmd[MAX_PATH+32]; swprintf(cmd, MAX_PATH+32, L"/s \"%s\"", sp);
            SHELLEXECUTEINFOW sei = {sizeof(sei)}; sei.fMask = SEE_MASK_NOCLOSEPROCESS; sei.lpFile = L"diskpart.exe"; sei.lpParameters = cmd; sei.nShow = SW_HIDE;
            if (ShellExecuteExW(&sei) && sei.hProcess) { WaitForSingleObject(sei.hProcess, 180000); CloseHandle(sei.hProcess); }
            DeleteFileW(sp);
        }
        wcscpy(g_workerMsg, tr(L"Partitionierung abgeschlossen.", L"Partitioning completed."));
    } else if (wa->mode == 6) {
        HANDLE h = CreateFileW(wa->dev.devNode, GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
        if (h == INVALID_HANDLE_VALUE) h = CreateFileW(wa->dev.devNode, GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) wcscpy(g_workerMsg, tr(L"Speed-Test: Kein Lesezugriff.", L"Speed Test: Read access denied."));
        else {
            void* buf = VirtualAlloc(NULL, 1024*1024, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE); DWORD ts = GetTickCount(), br = 0; ULONGLONG tot = 0;
            for (int m = 0; m < 64; m++) { if (!ReadFile(h, buf, 1024*1024, &br, NULL) || br == 0) break; tot += br; }
            DWORD dt = GetTickCount() - ts; if (dt == 0) dt = 1;
            double mbps = ((double)tot/1000000.0)/((double)dt/1000.0), mibps = ((double)tot/1048576.0)/((double)dt/1000.0);
            const wchar_t* bus = mbps>165?L"Ultra320 Wide LVD (320 MB/s)":(mbps>85?L"Ultra160 Wide LVD (160 MB/s)":(mbps>42?L"Ultra2 Wide LVD (80 MB/s)":(mbps>21?L"Ultra-Wide (40 MB/s)":(mbps>10.5?L"Fast-Wide (20 MB/s)":(mbps>5.2?L"Fast-SCSI (10 MB/s)":L"SCSI-1 Async (5 MB/s)")))));
            VirtualFree(buf, 0, MEM_RELEASE); CloseHandle(h);
            swprintf(g_workerMsg, 512, L"Speed PhysicalDrive%d: %.2f MB/s (%.2f MiB/s) — [%s]", wa->dev.physDrive, mbps, mibps, bus);
        }
    } else if (wa->mode == 7) {
        int idx = (int)SendMessageW(g_combo, CB_GETCURSEL, 0, 0);
        if (idx >= 0 && idx < g_ctrlCount) {
            int selPort = g_ctrls[idx].port;
            for (int i = 0; i < g_devCount; i++) if (g_devs[i].port == selPort && !g_devs[i].isSystemLocked) { dismountAndUnlockDisk(&g_devs[i]); if ((g_devs[i].devType&0x1F)==0) { UCHAR sc[6]={0x1B,0,0,0,1,0}; sendScsiCdbDev(&g_devs[i], sc, 6, SCSI_IOCTL_DATA_UNSPECIFIED, NULL, 0, NULL); setDiskOffline(g_devs[i].physDrive, FALSE); } }
            wchar_t p[32]; swprintf(p, 32, L"\\\\.\\Scsi%d:", selPort);
            HANDLE hp = CreateFileW(p, GENERIC_READ|GENERIC_WRITE, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (hp != INVALID_HANDLE_VALUE) { DWORD r=0; DeviceIoControl(hp, IOCTL_SCSI_RESCAN_BUS, NULL, 0, NULL, 0, &r, NULL); CloseHandle(hp); }
        }
        wcscpy(g_workerMsg, tr(L"Reset && Scan abgeschlossen.", L"Reset & scan completed."));
    }
    g_spinnerActive = FALSE; free(wa); PostMessageW(g_hwnd, WM_WORKER_DONE, 0, 0); return 0;
}

static ScsiDevice g_dlgTarget;
static int g_dlgPartNum = -1;

static void loadSettings(void) {
    GetModuleFileNameW(NULL, g_iniPath, MAX_PATH);
    wchar_t* sl = wcsrchr(g_iniPath, L'\\'); if (sl) wcscpy(sl+1, L"SCSI-Hasi.ini"); else wcscpy(g_iniPath, L"SCSI-Hasi.ini");
    g_en = GetPrivateProfileIntW(L"Settings", L"English", 0, g_iniPath) != 0;
    g_mailEnabled = GetPrivateProfileIntW(L"Mail", L"Enabled", 0, g_iniPath) != 0;
    g_trayMode = GetPrivateProfileIntW(L"Settings", L"TrayMode", 0, g_iniPath) != 0;
    GetPrivateProfileStringW(L"Mail", L"To", L"", g_mailTo, 128, g_iniPath);
    GetPrivateProfileStringW(L"Mail", L"Host", L"", g_mailHost, 128, g_iniPath);
    GetPrivateProfileStringW(L"Mail", L"Port", L"587", g_mailPort, 16, g_iniPath);
    GetPrivateProfileStringW(L"Mail", L"User", L"", g_mailUser, 128, g_iniPath);
    GetPrivateProfileStringW(L"Mail", L"Pass", L"", g_mailPass, 128, g_iniPath);
}
static void saveSettings(void) {
    WritePrivateProfileStringW(L"Settings", L"English", g_en ? L"1" : L"0", g_iniPath);
    WritePrivateProfileStringW(L"Settings", L"TrayMode", g_trayMode ? L"1" : L"0", g_iniPath);
    WritePrivateProfileStringW(L"Mail", L"Enabled", g_mailEnabled ? L"1" : L"0", g_iniPath);
    WritePrivateProfileStringW(L"Mail", L"To", g_mailTo, g_iniPath);
    WritePrivateProfileStringW(L"Mail", L"Host", g_mailHost, g_iniPath);
    WritePrivateProfileStringW(L"Mail", L"Port", g_mailPort, g_iniPath);
    WritePrivateProfileStringW(L"Mail", L"User", g_mailUser, g_iniPath);
    WritePrivateProfileStringW(L"Mail", L"Pass", g_mailPass, g_iniPath);
}
static BOOL mountDeviceVolumes(ScsiDevice* d, int onlyPartIdx) {
    BOOL any = FALSE; DWORD mask = GetLogicalDrives();
    for (int p = 0; p < d->partCount; p++) {
        if (onlyPartIdx >= 0 && p != onlyPartIdx) continue;
        if (d->parts[p].letter[0] || !d->parts[p].volGuid[0]) continue;
        for (int L = 3; L < 26; L++) if (!(mask & (1<<L))) { wchar_t m[8]; swprintf(m, 8, L"%c:\\", L'A'+L); if (SetVolumeMountPointW(m, d->parts[p].volGuid)) { mask |= (1<<L); any = TRUE; break; } }
    }
    return any;
}
static BOOL unmountDeviceVolumes(ScsiDevice* d, int onlyPartIdx) {
    BOOL any = FALSE;
    for (int p = 0; p < d->partCount; p++) {
        if (onlyPartIdx >= 0 && p != onlyPartIdx) continue;
        if (d->parts[p].letter[0]) {
            wchar_t vp[16]; swprintf(vp, 16, L"\\\\.\\%c:", d->parts[p].letter[0]);
            HANDLE hv = CreateFileW(vp, GENERIC_READ|GENERIC_WRITE, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (hv != INVALID_HANDLE_VALUE) { DWORD r=0; DeviceIoControl(hv, FSCTL_LOCK_VOLUME, NULL,0,NULL,0,&r,NULL); DeviceIoControl(hv, FSCTL_DISMOUNT_VOLUME, NULL,0,NULL,0,&r,NULL); CloseHandle(hv); }
            if (DeleteVolumeMountPointW(d->parts[p].letter)) any = TRUE;
        }
    }
    return any;
}
static LRESULT CALLBACK PartDlgProc(HWND hw, UINT m, WPARAM wp, LPARAM lp) {
    static HWND cbS, cbC, cbF, edL, chkQ;
    if (m == WM_CREATE) {
        HWND l1 = CreateWindowW(L"STATIC", tr(L"Partitionsschema:", L"Partition Scheme:"), WS_CHILD|WS_VISIBLE, 15, 16, 150, 20, hw, NULL, NULL, NULL);
        cbS = CreateWindowW(L"COMBOBOX", NULL, WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST, 175, 13, 265, 90, hw, (HMENU)IDD_PART_SCHEME, NULL, NULL);
        SendMessageW(cbS, CB_ADDSTRING, 0, (LPARAM)L"MBR (Master Boot Record — XP / Retro)"); SendMessageW(cbS, CB_ADDSTRING, 0, (LPARAM)L"GPT (GUID Partition Table — Modern)"); SendMessageW(cbS, CB_SETCURSEL, 0, 0); if (g_dlgPartNum > 0) { EnableWindow(cbS, FALSE); EnableWindow(cbC, FALSE); }
        HWND l2 = CreateWindowW(L"STATIC", tr(L"Anzahl Partitionen:", L"Partition Count:"), WS_CHILD|WS_VISIBLE, 15, 48, 150, 20, hw, NULL, NULL, NULL);
        cbC = CreateWindowW(L"COMBOBOX", NULL, WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST, 175, 45, 265, 110, hw, (HMENU)IDD_PART_COUNT, NULL, NULL);
        SendMessageW(cbC, CB_ADDSTRING, 0, (LPARAM)tr(L"1 Partition (100 %)", L"1 Partition (100 %)")); SendMessageW(cbC, CB_ADDSTRING, 0, (LPARAM)tr(L"2 Partitionen (50 % / 50 %)", L"2 Partitions (50 % / 50 %)")); SendMessageW(cbC, CB_ADDSTRING, 0, (LPARAM)tr(L"3 Partitionen (34 % / 33 % / 33 %)", L"3 Partitions (34 % / 33 % / 33 %)")); SendMessageW(cbC, CB_SETCURSEL, 0, 0);
        HWND l3 = CreateWindowW(L"STATIC", tr(L"Dateisystem:", L"Filesystem:"), WS_CHILD|WS_VISIBLE, 15, 80, 150, 20, hw, NULL, NULL, NULL);
        cbF = CreateWindowW(L"COMBOBOX", NULL, WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST, 175, 77, 265, 120, hw, (HMENU)IDD_PART_FS, NULL, NULL);
        SendMessageW(cbF, CB_ADDSTRING, 0, (LPARAM)L"exFAT (Universal)"); SendMessageW(cbF, CB_ADDSTRING, 0, (LPARAM)L"NTFS (Windows XP–11)"); SendMessageW(cbF, CB_ADDSTRING, 0, (LPARAM)L"FAT32 (Retro / Mac / DOS)"); SendMessageW(cbF, CB_ADDSTRING, 0, (LPARAM)L"ReFS (Server / Workstation)"); SendMessageW(cbF, CB_SETCURSEL, 1, 0);
        HWND l4 = CreateWindowW(L"STATIC", tr(L"Volume-Name:", L"Volume Label:"), WS_CHILD|WS_VISIBLE, 15, 112, 150, 20, hw, NULL, NULL, NULL);
        edL = CreateWindowW(L"EDIT", L"SCSI_DISK", WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL, 175, 109, 265, 24, hw, (HMENU)IDD_PART_LABEL, NULL, NULL);
        chkQ = CreateWindowW(L"BUTTON", tr(L"Schnellformatierung (Quick Format)", L"Quick Format"), WS_CHILD|WS_VISIBLE|BS_AUTOCHECKBOX, 175, 142, 265, 22, hw, (HMENU)IDD_PART_QUICK, NULL, NULL); SendMessageW(chkQ, BM_SETCHECK, BST_CHECKED, 0);
        HWND bOk = CreateWindowW(L"BUTTON", tr(L"Starten", L"Start"), WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON, 225, 180, 110, 28, hw, (HMENU)IDD_PART_OK, NULL, NULL);
        HWND bCa = CreateWindowW(L"BUTTON", tr(L"Abbrechen", L"Cancel"), WS_CHILD|WS_VISIBLE, 345, 180, 95, 28, hw, (HMENU)IDD_PART_CANCEL, NULL, NULL);
        HWND a[] = {l1,cbS,l2,cbC,l3,cbF,l4,edL,chkQ,bOk,bCa}; for (int k=0;k<11;k++) SendMessageW(a[k], WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    } else if (m == WM_COMMAND) {
        if (LOWORD(wp) == IDD_PART_CANCEL) DestroyWindow(hw);
        else if (LOWORD(wp) == IDD_PART_OK) {
            WorkerArgs* wa = (WorkerArgs*)calloc(1, sizeof(WorkerArgs)); wa->mode = 5; wa->dev = g_dlgTarget;
            wa->schemeIdx = (g_dlgPartNum > 0) ? -1 : (int)SendMessageW(cbS, CB_GETCURSEL, 0, 0); wa->partCount = (g_dlgPartNum > 0) ? g_dlgPartNum : ((int)SendMessageW(cbC, CB_GETCURSEL, 0, 0) + 1);
            wa->fsIdx = (int)SendMessageW(cbF, CB_GETCURSEL, 0, 0); wa->quickFmt = (SendMessageW(chkQ, BM_GETCHECK, 0, 0) == BST_CHECKED);
            GetWindowTextW(edL, wa->volLabel, 63); DestroyWindow(hw); setBusy(TRUE, FALSE);
            setStatus(tr(L"Partitioniere & formatiere Laufwerk...", L"Partitioning & formatting drive..."));
            CloseHandle(CreateThread(NULL, 0, workerThreadProc, wa, 0, NULL));
        }
    } else if (m == WM_CLOSE) DestroyWindow(hw);
    else return DefWindowProcW(hw, m, wp, lp);
    return 0;
}

static LRESULT CALLBACK LlFmtDlgProc(HWND hw, UINT m, WPARAM wp, LPARAM lp) {
    static HWND rZ, rC, rS, edC;
    if (m == WM_CREATE) {
        HWND l1 = CreateWindowW(L"STATIC", tr(L"ACHTUNG: Alle Sektoren werden unwiderruflich gelöscht!", L"WARNING: All sectors will be permanently erased!"), WS_CHILD|WS_VISIBLE, 15, 14, 440, 20, hw, NULL, NULL, NULL);
        rZ = CreateWindowW(L"BUTTON", tr(L"Zero-Fill (Komplett mit 0x00 überschreiben — abbrechbar)", L"Zero-Fill (Overwrite all sectors with 0x00 — cancellable)"), WS_CHILD|WS_VISIBLE|BS_AUTORADIOBUTTON|WS_GROUP, 20, 42, 435, 22, hw, (HMENU)IDD_LL_ZERO, NULL, NULL);
        rC = CreateWindowW(L"BUTTON", tr(L"Hardware SCSI FORMAT UNIT (CDB 0x04 — echte Plattenformatierung)", L"Hardware SCSI FORMAT UNIT (CDB 0x04 — true drive format)"), WS_CHILD|WS_VISIBLE|BS_AUTORADIOBUTTON, 20, 68, 435, 22, hw, (HMENU)IDD_LL_CDB04, NULL, NULL);
        rS = CreateWindowW(L"BUTTON", L"SCSI MODE SELECT: Write-Protect (SWP=0)", WS_CHILD|WS_VISIBLE|BS_AUTORADIOBUTTON, 20, 94, 435, 22, hw, (HMENU)IDD_LL_SWP, NULL, NULL);
        SendMessageW(rZ, BM_SETCHECK, BST_CHECKED, 0);
        HWND l2 = CreateWindowW(L"STATIC", tr(L"Zum Bestätigen \x27ZERO\x27 oder \x27NULLEN\x27 eingeben:", L"Type \x27ZERO\x27 or \x27NULLEN\x27 to confirm:"), WS_CHILD|WS_VISIBLE, 15, 128, 270, 20, hw, NULL, NULL, NULL);
        edC = CreateWindowW(L"EDIT", L"", WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL, 290, 125, 155, 24, hw, (HMENU)IDD_LL_CONFIRM, NULL, NULL);
        HWND bOk = CreateWindowW(L"BUTTON", tr(L"Starten", L"Start"), WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON, 235, 165, 105, 28, hw, (HMENU)IDD_LL_OK, NULL, NULL);
        HWND bCa = CreateWindowW(L"BUTTON", tr(L"Abbrechen", L"Cancel"), WS_CHILD|WS_VISIBLE, 350, 165, 95, 28, hw, (HMENU)IDD_LL_CANCEL, NULL, NULL);
        HWND a[] = {l1,rZ,rC,rS,l2,edC,bOk,bCa}; for (int k=0;k<8;k++) SendMessageW(a[k], WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    } else if (m == WM_COMMAND) {
        if (LOWORD(wp) == IDD_LL_CANCEL) DestroyWindow(hw);
        else if (LOWORD(wp) == IDD_LL_OK) {
            wchar_t cb[32]={0}; GetWindowTextW(edC, cb, 31);
            if (_wcsicmp(cb, L"ZERO")!=0 && _wcsicmp(cb, L"NULLEN")!=0) { setStatus(tr(L"Abgebrochen: Bestätigungswort falsch.", L"Aborted: Confirmation word mismatch.")); DestroyWindow(hw); return 0; }
            int mode = (SendMessageW(rC, BM_GETCHECK, 0, 0)==BST_CHECKED) ? 1 : ((SendMessageW(rS, BM_GETCHECK, 0, 0)==BST_CHECKED) ? 2 : 0);
            DestroyWindow(hw);
            if (mode == 2) {
                dismountAndUnlockDisk(&g_dlgTarget);
                UCHAR pm[12]={0,0,0,0,0x0A,0x06,0,0,0,0,0,0}, cdb[6]={0x15,0x11,0,0,12,0};
                BOOL ok = sendScsiCdbDev(&g_dlgTarget, cdb, 6, SCSI_IOCTL_DATA_OUT, pm, 12, NULL);
                setStatus(ok ? tr(L"Write-Protect (SWP=0) gelöscht.", L"Write-Protect (SWP=0) cleared.") : tr(L"MODE SELECT (SWP=0) abgelehnt.", L"MODE SELECT (SWP=0) rejected."));
            } else {
                WorkerArgs* wa = (WorkerArgs*)calloc(1, sizeof(WorkerArgs)); wa->mode = mode; wa->dev = g_dlgTarget;
                setBusy(TRUE, mode == 0);
                const wchar_t* m04 = tr(L"Hardware SCSI FORMAT UNIT (0x04) läuft — bitte warten (5–15 Min.)...", L"Hardware SCSI FORMAT UNIT (0x04) running — please wait (5–15 min)..."); setStatus(mode == 0 ? tr(L"Starte Zero-Fill (0x00)...", L"Starting Zero-Fill (0x00)...") : m04); if (mode == 1) startSpinner(m04);
                CloseHandle(CreateThread(NULL, 0, workerThreadProc, wa, 0, NULL));
            }
        }
    } else if (m == WM_CLOSE) DestroyWindow(hw);
    else return DefWindowProcW(hw, m, wp, lp);
    return 0;
}
static LRESULT CALLBACK SettingsDlgProc(HWND hw, UINT m, WPARAM wp, LPARAM lp) {
    static HWND chkEn, edTo, edHost, edPort, edUser, edPass, chkTray;
    if (m == WM_CREATE) {
        chkEn = CreateWindowW(L"BUTTON", tr(L"E-Mail-Report bei Abschluss (LL-Format / Backup / Restore) senden", L"Send email report on completion (LL-Format / Backup / Restore)"), WS_CHILD|WS_VISIBLE|BS_AUTOCHECKBOX, 15, 14, 435, 22, hw, (HMENU)IDD_MAIL_ENABLE, NULL, NULL);
        SendMessageW(chkEn, BM_SETCHECK, g_mailEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
        HWND l1 = CreateWindowW(L"STATIC", tr(L"Empfänger-Adresse:", L"Recipient Email:"), WS_CHILD|WS_VISIBLE, 15, 46, 155, 20, hw, NULL, NULL, NULL);
        edTo = CreateWindowW(L"EDIT", g_mailTo, WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL, 175, 43, 270, 24, hw, (HMENU)IDD_MAIL_TO, NULL, NULL);
        HWND l2 = CreateWindowW(L"STATIC", L"SMTP Host:", WS_CHILD|WS_VISIBLE, 15, 78, 155, 20, hw, NULL, NULL, NULL);
        edHost = CreateWindowW(L"EDIT", g_mailHost, WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL, 175, 75, 270, 24, hw, (HMENU)IDD_MAIL_HOST, NULL, NULL);
        HWND l3 = CreateWindowW(L"STATIC", L"SMTP Port (587/465):", WS_CHILD|WS_VISIBLE, 15, 110, 155, 20, hw, NULL, NULL, NULL);
        edPort = CreateWindowW(L"EDIT", g_mailPort, WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL, 175, 107, 270, 24, hw, (HMENU)IDD_MAIL_PORT, NULL, NULL);
        HWND l4 = CreateWindowW(L"STATIC", tr(L"SMTP Benutzer:", L"SMTP User:"), WS_CHILD|WS_VISIBLE, 15, 142, 155, 20, hw, NULL, NULL, NULL);
        edUser = CreateWindowW(L"EDIT", g_mailUser, WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL, 175, 139, 270, 24, hw, (HMENU)IDD_MAIL_USER, NULL, NULL);
        HWND l5 = CreateWindowW(L"STATIC", tr(L"SMTP Passwort:", L"SMTP Password:"), WS_CHILD|WS_VISIBLE, 15, 174, 155, 20, hw, NULL, NULL, NULL);
        edPass = CreateWindowW(L"EDIT", g_mailPass, WS_CHILD|WS_VISIBLE|WS_BORDER|ES_PASSWORD|ES_AUTOHSCROLL, 175, 171, 270, 24, hw, (HMENU)IDD_MAIL_PASS, NULL, NULL);
        chkTray = CreateWindowW(L"BUTTON", tr(L"System-Tray Icon aktivieren (Minimieren in Taskleiste)", L"Enable System Tray icon"), WS_CHILD|WS_VISIBLE|BS_AUTOCHECKBOX, 15, 204, 430, 22, hw, (HMENU)IDD_MAIL_TRAY, NULL, NULL);
        SendMessageW(chkTray, BM_SETCHECK, g_trayMode ? BST_CHECKED : BST_UNCHECKED, 0);
        HWND bTst = CreateWindowW(L"BUTTON", tr(L"Test-E-Mail senden", L"Send Test Email"), WS_CHILD|WS_VISIBLE, 15, 238, 155, 28, hw, (HMENU)IDD_MAIL_TEST, NULL, NULL);
        HWND bSav = CreateWindowW(L"BUTTON", tr(L"Speichern", L"Save"), WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON, 325, 238, 120, 28, hw, (HMENU)IDD_MAIL_SAVE, NULL, NULL);
        HWND a[] = {chkEn,l1,edTo,l2,edHost,l3,edPort,l4,edUser,l5,edPass,chkTray,bTst,bSav}; for (int k=0;k<14;k++) SendMessageW(a[k], WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    } else if (m == WM_COMMAND) {
        if (LOWORD(wp) == IDD_MAIL_TO && HIWORD(wp) == EN_KILLFOCUS) {
            wchar_t addr[128]={0}, curH[128]={0}; GetWindowTextW(edTo, addr, 127); GetWindowTextW(edHost, curH, 127);
            if (!curH[0]) {
                if (wcsstr(addr, L"@web.de")) SetWindowTextW(edHost, L"smtp.web.de");
                else if (wcsstr(addr, L"@gmx.")) SetWindowTextW(edHost, L"mail.gmx.net");
                else if (wcsstr(addr, L"@gmail.")) SetWindowTextW(edHost, L"gmail.com");
                else if (wcsstr(addr, L"@t-online.")) SetWindowTextW(edHost, L"securesmtp.t-online.de");
                else if (wcsstr(addr, L"@icloud.") || wcsstr(addr, L"@me.com")) SetWindowTextW(edHost, L"me.com");
            }
        } else if (LOWORD(wp) == IDD_MAIL_TEST || LOWORD(wp) == IDD_MAIL_SAVE) {
            g_mailEnabled = (SendMessageW(chkEn, BM_GETCHECK, 0, 0) == BST_CHECKED);
            g_trayMode = (SendMessageW(chkTray, BM_GETCHECK, 0, 0) == BST_CHECKED);
            GetWindowTextW(edTo, g_mailTo, 127); GetWindowTextW(edHost, g_mailHost, 127);
            GetWindowTextW(edPort, g_mailPort, 15); GetWindowTextW(edUser, g_mailUser, 127); GetWindowTextW(edPass, g_mailPass, 127);
            saveSettings();
            if (LOWORD(wp) == IDD_MAIL_TEST) sendReportEmail(L"[SCSI-Hasi] Test-Report", L"Test-Nachricht von SCSI-Hasi Windows.", TRUE);
            else { setStatus(tr(L"Einstellungen gespeichert.", L"Settings saved.")); DestroyWindow(hw); }
        }
    } else if (m == WM_CLOSE) DestroyWindow(hw);
    else return DefWindowProcW(hw, m, wp, lp);
    return 0;
}

static LRESULT CALLBACK AboutDlgProc(HWND hw, UINT m, WPARAM wp, LPARAM lp) {
    static int clicks = 0, step = -1;
    static COLORREF descColor = RGB(0,0,0);
    static HWND bBunny, lblTitle, lblDesc, bGrenade;
    if (m == WM_CREATE) {
        clicks = 0; step = -1; descColor = RGB(0,0,0);
        bBunny = CreateWindowW(L"BUTTON", L"", WS_CHILD|WS_VISIBLE|BS_ICON|BS_FLAT, 162, 12, 96, 96, hw, (HMENU)IDD_ABOUT_BUNNY, NULL, NULL);
        SendMessageW(bBunny, BM_SETIMAGE, IMAGE_ICON, (LPARAM)(g_iconBig ? g_iconBig : g_icon));
        lblTitle = CreateWindowW(L"STATIC", L"SCSI-Hasi v1.0 (Windows XP–11)", WS_CHILD|WS_VISIBLE|SS_CENTER, 20, 114, 380, 24, hw, NULL, NULL, NULL);
        lblDesc = CreateWindowW(L"STATIC", tr(L"Universal SCSI Bus Manager für Windows.\n© 2026 Tom Conrads & Gemini · GNU GPL v3\nHAFTUNGSAUSSCHLUSS: Nutzung auf eigenes Risiko!", L"Universal SCSI Bus Manager for Windows.\n© 2026 Tom Conrads & Gemini · GNU GPL v3\nDISCLAIMER: Use at your own risk!"), WS_CHILD|WS_VISIBLE|SS_CENTER, 20, 144, 380, 62, hw, (HMENU)IDD_ABOUT_DESC, NULL, NULL);
        bGrenade = CreateWindowW(L"BUTTON", tr(L"💣 Heilige Handgranate zünden", L"💣 Throw Holy Hand Grenade"), WS_CHILD, 95, 214, 230, 30, hw, (HMENU)IDD_ABOUT_GRENADE, NULL, NULL);
        SendMessageW(lblTitle, WM_SETFONT, (WPARAM)g_titleFont, TRUE);
        SendMessageW(lblDesc, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
        SendMessageW(bGrenade, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    } else if (m == WM_CTLCOLORSTATIC && (HWND)lp == lblDesc) {
        SetTextColor((HDC)wp, descColor); SetBkMode((HDC)wp, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    } else if (m == WM_COMMAND) {
        if (LOWORD(wp) == IDD_ABOUT_BUNNY) {
            clicks++;
            RECT rc; GetWindowRect(bBunny, &rc); MapWindowPoints(HWND_DESKTOP, hw, (LPPOINT)&rc, 2);
            MoveWindow(bBunny, rc.left, rc.top - 10, 96, 96, TRUE); Sleep(70); MoveWindow(bBunny, rc.left, rc.top, 96, 96, TRUE);
            if (clicks >= 3) {
                clicks = 0; descColor = RGB(210, 0, 0);
                SetWindowTextW(lblDesc, tr(L"⚠️ DAS IST KEIN GEWÖHNLICHES KARNICKEL! ⚠️\nDas ist ein KILLER! Mit riesigen, spitzen... ZÄHNEN!\nZücke die Heilige Handgranate von Antiochia!", L"⚠️ THAT\x27S NO ORDINARY RABBIT! ⚠️\nIt\x27s a KILLER! With huge, sharp... TEETH!\nBring forth the Holy Hand Grenade of Antioch!"));
                InvalidateRect(lblDesc, NULL, TRUE); ShowWindow(bGrenade, SW_SHOW);
                setStatus(tr(L"⚠️ ALARM: Killer-Karnickel auf dem SCSI-Bus gesichtet!", L"⚠️ ALERT: Killer Rabbit spotted on the SCSI bus!"));
            }
        } else if (LOWORD(wp) == IDD_ABOUT_GRENADE) {
            EnableWindow(bGrenade, FALSE); step = 0; SetTimer(hw, 1, 1300, NULL);
            SetWindowTextW(lblDesc, tr(L"📜 „Zähle bis Drei! Nicht bis Vier, nicht bis Zwei...“", L"📜 \"Count to Three! No more, no less...\""));
        }
    } else if (m == WM_TIMER) {
        step++;
        if (step == 1) { SetWindowTextW(lblDesc, tr(L"1️⃣ „Eins!...“", L"1️⃣ \"One!...\"")); MessageBeep(MB_OK); }
        else if (step == 2) { SetWindowTextW(lblDesc, tr(L"2️⃣ „Zwei!...“", L"2️⃣ \"Two!...\"")); MessageBeep(MB_OK); }
        else if (step == 3) { SetWindowTextW(lblDesc, tr(L"5️⃣ „Fünf!“ — („Drei, Herr!“)", L"5️⃣ \"Five!\" — (\"Three, sir!\")")); MessageBeep(MB_ICONEXCLAMATION); }
        else if (step == 4) {
            SetWindowTextW(lblDesc, tr(L"3️⃣ „DREI!“ 💥", L"3️⃣ \"THREE!\" 💥")); MessageBeep(MB_ICONHAND);
            RECT wf; GetWindowRect(hw, &wf);
            for (int k = 0; k < 4; k++) { SetWindowPos(hw, NULL, wf.left+14, wf.top-8, 0, 0, SWP_NOSIZE|SWP_NOZORDER); Sleep(45); SetWindowPos(hw, NULL, wf.left-14, wf.top+8, 0, 0, SWP_NOSIZE|SWP_NOZORDER); Sleep(45); }
            SetWindowPos(hw, NULL, wf.left, wf.top, 0, 0, SWP_NOSIZE|SWP_NOZORDER);
        } else {
            KillTimer(hw, 1); descColor = RGB(0, 145, 0);
            SetWindowTextW(lblDesc, tr(L"✨ „Amen.“ Das Killer-Karnickel ist besänftigt.\n50-Pol Centronics Terminierung sitzt bombenfest!", L"✨ \"Amen.\" The Killer Rabbit is appeased.\n50-pin Centronics termination is rock solid!"));
            InvalidateRect(lblDesc, NULL, TRUE); ShowWindow(bGrenade, SW_HIDE); EnableWindow(bGrenade, TRUE);
        }
    } else if (m == WM_CLOSE) { KillTimer(hw, 1); DestroyWindow(hw); }
    else return DefWindowProcW(hw, m, wp, lp);
    return 0;
}

static void updateLanguageTexts(void) {
    SetWindowTextW(g_bMount, tr(L"Mount Volumes", L"Mount Volumes"));
    SetWindowTextW(g_bUnmount, tr(L"Unmount", L"Unmount"));
    SetWindowTextW(g_bEject, tr(L"Eject / Spin-Down", L"Eject / Spin-Down"));
    SetWindowTextW(g_bAbout, tr(L"Über SCSI-Hasi", L"About SCSI-Hasi"));
    SetWindowTextW(g_bReset, tr(L"Reset && Scan", L"Reset && Scan"));
    SetWindowTextW(g_bRescan, tr(L"Rescan Bus", L"Rescan Bus"));
    SetWindowTextW(g_bPart, tr(L"Partitionieren...", L"Partition..."));
    SetWindowTextW(g_bFmt, tr(L"Formatieren...", L"Format..."));
    SetWindowTextW(g_bLLFmt, tr(L"LL-Format (00/04)...", L"LL-Format (00/04)..."));
    SetWindowTextW(g_bBackup, tr(L"Backup .img", L"Backup .img"));
    SetWindowTextW(g_bRestore, tr(L"Restore .img/.hda", L"Restore .img/.hda"));
    SetWindowTextW(g_bSpeed, tr(L"Speed-Test", L"Speed Test"));
    SetWindowTextW(g_bCancel, tr(L"✕ Abbruch", L"✕ Abort"));
    refreshTree();
}
#ifndef IOCTL_DISK_SET_DISK_ATTRIBUTES
#define IOCTL_DISK_SET_DISK_ATTRIBUTES CTL_CODE(IOCTL_DISK_BASE, 0x003d, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
typedef struct _SET_DISK_ATTRIBUTES { DWORD Version; BOOLEAN Persist; BYTE Reserved1[3]; DWORDLONG Attributes; DWORDLONG AttributesMask; DWORD Reserved2[4]; } SET_DISK_ATTRIBUTES;
#define DISK_ATTRIBUTE_OFFLINE 0x0000000000000001ULL
#endif
static void setDiskOffline(int physDrive, BOOL offline) {
    if (physDrive < 0) return;
    wchar_t dp[64]; swprintf(dp, 64, L"\\\\.\\PhysicalDrive%d", physDrive);
    HANDLE h = CreateFileW(dp, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    SET_DISK_ATTRIBUTES sda = { sizeof(sda), FALSE, {0}, offline ? DISK_ATTRIBUTE_OFFLINE : 0, DISK_ATTRIBUTE_OFFLINE, {0} };
    DWORD ret = 0;
    DeviceIoControl(h, IOCTL_DISK_SET_DISK_ATTRIBUTES, &sda, sizeof(sda), NULL, 0, &ret, NULL);
    DeviceIoControl(h, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &ret, NULL);
    CloseHandle(h);
}
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CREATE) {
        g_uiFont = CreateFontW(-12,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
        g_titleFont = CreateFontW(-17,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,FIXED_PITCH|FF_MODERN,L"Consolas");
        g_monoFont = CreateFontW(-13,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,FIXED_PITCH|FF_MODERN,L"Consolas");
        g_bHdrIcon = CreateWindowW(L"BUTTON", L"", WS_CHILD|WS_VISIBLE|BS_ICON|BS_FLAT, 12, 8, 36, 36, hwnd, (HMENU)IDC_HEADER_ICON, NULL, NULL);
        SendMessageW(g_bHdrIcon, BM_SETIMAGE, IMAGE_ICON, (LPARAM)(g_iconHeader ? g_iconHeader : g_icon));
        g_lblTitle = CreateWindowW(L"STATIC", L"SCSI-Hasi", WS_CHILD|WS_VISIBLE, 54, 15, 105, 24, hwnd, NULL, NULL, NULL);
        g_combo = CreateWindowW(L"COMBOBOX", NULL, WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST, 165, 13, 705, 200, hwnd, (HMENU)IDC_CTRL_COMBO, NULL, NULL);
        g_bSettings = CreateWindowW(L"BUTTON", L"⚙", WS_CHILD|WS_VISIBLE, 878, 12, 34, 28, hwnd, (HMENU)IDC_SETTINGS_BTN, NULL, NULL);
        g_bLangDe = CreateWindowW(L"BUTTON", L"DE", WS_CHILD|WS_VISIBLE, 918, 12, 38, 28, hwnd, (HMENU)IDC_LANG_DE_BTN, NULL, NULL);
        g_bLangEn = CreateWindowW(L"BUTTON", L"EN", WS_CHILD|WS_VISIBLE, 960, 12, 38, 28, hwnd, (HMENU)IDC_LANG_EN_BTN, NULL, NULL);
        g_tree = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, NULL, WS_CHILD|WS_VISIBLE|TVS_HASLINES|TVS_HASBUTTONS|TVS_LINESATROOT|TVS_SHOWSELALWAYS, 12, 50, 986, 370, hwnd, (HMENU)IDC_TREEVIEW, NULL, NULL);
        g_bMount = CreateWindowW(L"BUTTON", L"Mount Volumes", WS_CHILD|WS_VISIBLE, 12, 428, 120, 28, hwnd, (HMENU)IDC_MOUNT_BTN, NULL, NULL);
        g_bUnmount = CreateWindowW(L"BUTTON", L"Unmount", WS_CHILD|WS_VISIBLE, 138, 428, 95, 28, hwnd, (HMENU)IDC_UNMOUNT_BTN, NULL, NULL);
        g_bEject = CreateWindowW(L"BUTTON", L"Eject / Spin-Down", WS_CHILD|WS_VISIBLE, 239, 428, 130, 28, hwnd, (HMENU)IDC_EJECT_BTN, NULL, NULL);
        g_bAbout = CreateWindowW(L"BUTTON", L"Über SCSI-Hasi", WS_CHILD|WS_VISIBLE, 375, 428, 120, 28, hwnd, (HMENU)IDC_ABOUT_BTN, NULL, NULL);
        g_bReset = CreateWindowW(L"BUTTON", L"Reset && Scan", WS_CHILD|WS_VISIBLE, 774, 428, 110, 28, hwnd, (HMENU)IDC_RESET_BTN, NULL, NULL);
        g_bRescan = CreateWindowW(L"BUTTON", L"Rescan Bus", WS_CHILD|WS_VISIBLE, 890, 428, 108, 28, hwnd, (HMENU)IDC_RESCAN_BTN, NULL, NULL);
        g_bPart = CreateWindowW(L"BUTTON", L"Partitionieren...", WS_CHILD|WS_VISIBLE, 12, 462, 120, 28, hwnd, (HMENU)IDC_PART_BTN, NULL, NULL);
        g_bFmt = CreateWindowW(L"BUTTON", L"Formatieren...", WS_CHILD|WS_VISIBLE, 138, 462, 115, 28, hwnd, (HMENU)IDC_FORMAT_BTN, NULL, NULL);
        g_bLLFmt = CreateWindowW(L"BUTTON", L"LL-Format (00/04)...", WS_CHILD|WS_VISIBLE, 259, 462, 140, 28, hwnd, (HMENU)IDC_LLFMT_BTN, NULL, NULL);
        g_bBackup = CreateWindowW(L"BUTTON", L"Backup .img", WS_CHILD|WS_VISIBLE, 650, 462, 105, 28, hwnd, (HMENU)IDC_BACKUP_BTN, NULL, NULL);
        g_bRestore = CreateWindowW(L"BUTTON", L"Restore .img/.hda", WS_CHILD|WS_VISIBLE, 761, 462, 125, 28, hwnd, (HMENU)IDC_RESTORE_BTN, NULL, NULL);
        g_bSpeed = CreateWindowW(L"BUTTON", L"Speed-Test", WS_CHILD|WS_VISIBLE, 892, 462, 106, 28, hwnd, (HMENU)IDC_SPEED_BTN, NULL, NULL);
        g_status = CreateWindowW(L"STATIC", L"Bereit. Pfeil ▶ öffnet Partitionen · Doppelklick zeigt SCSI & SMART-Details.", WS_CHILD|WS_VISIBLE, 12, 500, 700, 22, hwnd, (HMENU)IDC_STATUS, NULL, NULL);
        g_prog = CreateWindowExW(0, PROGRESS_CLASSW, NULL, WS_CHILD|PBS_MARQUEE, 720, 498, 175, 22, hwnd, (HMENU)IDC_PROGRESS, NULL, NULL);
        g_bCancel = CreateWindowW(L"BUTTON", L"✕ Abbruch", WS_CHILD|WS_VISIBLE|WS_DISABLED, 902, 496, 96, 25, hwnd, (HMENU)IDC_CANCEL_BTN, NULL, NULL);
        HWND ctrls[] = {g_combo,g_bSettings,g_bLangDe,g_bLangEn,g_bMount,g_bUnmount,g_bEject,g_bAbout,g_bReset,g_bRescan,g_bPart,g_bFmt,g_bLLFmt,g_bBackup,g_bRestore,g_bSpeed,g_status,g_bCancel};
        for (int i=0; i<18; i++) SendMessageW(ctrls[i], WM_SETFONT, (WPARAM)g_uiFont, TRUE);
        SendMessageW(g_lblTitle, WM_SETFONT, (WPARAM)g_titleFont, TRUE); SendMessageW(g_tree, WM_SETFONT, (WPARAM)g_monoFont, TRUE);
        ZeroMemory(&nid, sizeof(nid)); nid.cbSize = sizeof(nid); nid.hWnd = hwnd; nid.uID = 1; nid.uFlags = NIF_ICON|NIF_MESSAGE|NIF_TIP; nid.uCallbackMessage = WM_TRAYICON; nid.hIcon = g_icon;
        wcscpy(nid.szTip, L"SCSI-Hasi (Windows XP–11)"); Shell_NotifyIconW(NIM_ADD, &nid);
        updateLanguageTexts(); scanBuses(); refreshTree();
    } else if (msg == WM_NOTIFY) { if (((LPNMHDR)lp)->idFrom == IDC_TREEVIEW && ((LPNMHDR)lp)->code == NM_DBLCLK) inspectSelected(); }
    else if (msg == WM_TIMER && wp == 42) { if (!g_spinnerActive || !g_busy) { stopSpinner(); return 0; } static const wchar_t* sp[] = {L"[ | ]", L"[ / ]", L"[ - ]", L"[ \\ ]"}; DWORD sec=(GetTickCount()-g_busyStart)/1000; wchar_t bm[240]; swprintf(bm, 240, L"%s %s (%lu:%02lu)", sp[(GetTickCount()/250)%4], g_busyBase[0]?g_busyBase:tr(L"Bitte warten...",L"Please wait..."), sec/60, sec%60); SetWindowTextW(g_status, bm); }
    else if (msg == WM_TIMER && wp == 43) { KillTimer(hwnd, 43); stopSpinner(); setBusy(FALSE, FALSE); setStatus(tr(L"Spinner-Test sauber beendet!", L"Spinner test finished cleanly!")); }
    else if (msg == WM_WORKER_DONE) { stopSpinner(); setBusy(FALSE, FALSE); scanBuses(); refreshTree(); setStatus(g_workerMsg); if (wcsstr(g_workerMsg, L"Rejected") != NULL) MessageBoxW(hwnd, g_workerMsg, L"SCSI FORMAT UNIT (0x04) Diagnose", MB_OK | MB_ICONERROR); }
    else if (msg == WM_COMMAND) {
        int id = LOWORD(wp);
        if (id == IDC_CTRL_COMBO && HIWORD(wp) == CBN_SELCHANGE) refreshTree();
        else if (id == IDC_LANG_DE_BTN) { g_en = FALSE; saveSettings(); updateLanguageTexts(); }
        else if (id == IDC_LANG_EN_BTN) { g_en = TRUE; saveSettings(); updateLanguageTexts(); }
        else if (id == IDC_RESCAN_BTN) { scanBuses(); refreshTree(); setStatus(tr(L"Bus-Scan abgeschlossen.", L"Bus scan completed.")); }
        else if (id == IDC_RESET_BTN) { WorkerArgs* wa = (WorkerArgs*)calloc(1,sizeof(WorkerArgs)); wa->mode=7; setBusy(TRUE,FALSE); setStatus(tr(L"Melde Volumes ab & resette SCSI-Bus...", L"Unmounting volumes & resetting SCSI bus...")); CloseHandle(CreateThread(NULL,0,workerThreadProc,wa,0,NULL)); }
        else if (id == IDC_SETTINGS_BTN) CreateWindowExW(WS_EX_DLGMODALFRAME, L"ScsiHasiSetDlg", tr(L"Einstellungen", L"Settings"), WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE, 280, 220, 470, 315, hwnd, NULL, GetModuleHandleW(NULL), NULL);
        else if (id == IDC_ABOUT_BTN || id == IDC_HEADER_ICON) CreateWindowExW(WS_EX_DLGMODALFRAME, L"ScsiHasiAboutDlg", tr(L"Über SCSI-Hasi", L"About SCSI-Hasi"), WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE, 300, 210, 425, 290, hwnd, NULL, GetModuleHandleW(NULL), NULL);
        else if (id == IDC_CANCEL_BTN) { g_cancel = TRUE; setStatus(tr(L"Breche Vorgang ab...", L"Aborting operation...")); }
        else if (id == IDC_MOUNT_BTN) { ScsiDevice* d = getSelectedDevice(); if (checkWritableTarget(d, FALSE)) { if (d->devNode[0]) { HANDLE hd=CreateFileW(d->devNode,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL); if (hd!=INVALID_HANDLE_VALUE){DWORD r=0;DeviceIoControl(hd,IOCTL_DISK_UPDATE_PROPERTIES,NULL,0,NULL,0,&r,NULL);CloseHandle(hd);} } scanBuses(); BOOL ok=mountDeviceVolumes(d, g_selPartIdx);
            if (!ok && d->physDrive >= 0 && d->partCount > 0) {
                wchar_t sp[MAX_PATH]; GetTempPathW(MAX_PATH, sp); wcscat(sp, L"scsi_hasi_mnt.txt");
                FILE* mf = _wfopen(sp, L"wt");
                if (mf) {
                    fwprintf(mf, L"select disk %d\nonline disk noerr\n", d->physDrive);
                    if (g_selPartIdx >= 0 && g_selPartIdx < d->partCount) fwprintf(mf, L"select partition %d\nassign\n", d->parts[g_selPartIdx].num);
                    else for (int k = 0; k < d->partCount; k++) fwprintf(mf, L"select partition %d\nassign\n", d->parts[k].num);
                    fclose(mf);
                    wchar_t cm[MAX_PATH+32]; swprintf(cm, MAX_PATH+32, L"/s \"%s\"", sp);
                    SHELLEXECUTEINFOW sei={sizeof(sei)}; sei.fMask=SEE_MASK_NOCLOSEPROCESS; sei.lpFile=L"diskpart.exe"; sei.lpParameters=cm; sei.nShow=SW_HIDE;
                    if (ShellExecuteExW(&sei) && sei.hProcess) { WaitForSingleObject(sei.hProcess, 15000); CloseHandle(sei.hProcess); }
                    DeleteFileW(sp);
                }
            }
            scanBuses(); refreshTree();
            BOOL anyMtd = FALSE; for (int k = 0; k < d->partCount; k++) if (d->parts[k].letter[0]) anyMtd = TRUE;
            setStatus(ok ? tr(L"Partition(en) gemountet.", L"Partition(s) mounted.") : (anyMtd ? tr(L"Bereits gemountet.", L"Already mounted.") : tr(L"Kein Windows-Dateisystem erkannt (bitte formatieren).", L"No Windows filesystem found (please format)."))); } }
        else if (id == IDC_UNMOUNT_BTN) { ScsiDevice* d = getSelectedDevice(); if (checkWritableTarget(d, FALSE)) { BOOL ok=unmountDeviceVolumes(d, g_selPartIdx); scanBuses(); refreshTree(); setStatus(ok?tr(L"Abgemeldet (bereit zum Ausschalten).",L"Unmounted (safe to power off)."):tr(L"Keine gemounteten Volumes.",L"No mounted volumes.")); } }
        else if (id == IDC_EJECT_BTN) { ScsiDevice* d = getSelectedDevice(); if (checkWritableTarget(d, TRUE)) { dismountAndUnlockDisk(d); unmountDeviceVolumes(d, -1); setDiskOffline(d->physDrive, TRUE); Sleep(800); UCHAR tur[6]={0,0,0,0,0,0}; sendScsiCdbDev(d,tur,6,SCSI_IOCTL_DATA_UNSPECIFIED,NULL,0,NULL); Sleep(200); BOOL rem=((d->devType&0x1F)==1||(d->devType&0x1F)==5||(d->devType&0x1F)==7); UCHAR cdb[6]={0x1B,0,0,0,rem?2:0,0}; BOOL ok=sendScsiCdbDev(d,cdb,6,SCSI_IOCTL_DATA_UNSPECIFIED,NULL,0,NULL); if (!ok) { Sleep(300); ok=sendScsiCdbDev(d,cdb,6,SCSI_IOCTL_DATA_UNSPECIFIED,NULL,0,NULL); } for (int k=0; k<d->partCount; k++) d->parts[k].letter[0]=0; refreshTree(); setStatus(ok?tr(L"Eject / Spin-Down OK (Disk Offline).",L"Eject / Spin-Down OK (Disk Offline)."):tr(L"Vom Laufwerk abgelehnt.",L"Rejected by drive.")); } }
        else if (id == IDC_PART_BTN || id == IDC_FORMAT_BTN) { ScsiDevice* d = getSelectedDevice(); if (checkWritableTarget(d, FALSE)) { g_dlgTarget=*d; g_dlgPartNum = (id == IDC_FORMAT_BTN && g_selPartIdx >= 0 && g_selPartIdx < d->partCount) ? d->parts[g_selPartIdx].num : -1; wchar_t dt[128]; if (g_dlgPartNum > 0) swprintf(dt, 128, tr(L"Partition %d formatieren (gemischtes Laufwerk)", L"Format Partition %d (Mixed Drive)"), g_dlgPartNum); else wcscpy(dt, tr(L"Partitionieren & Formatieren", L"Partition & Format")); CreateWindowExW(WS_EX_DLGMODALFRAME, L"ScsiHasiPartDlg", dt, WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE, 260, 220, 465, 250, hwnd, NULL, GetModuleHandleW(NULL), NULL); } }
        else if (id == IDC_LLFMT_BTN) { ScsiDevice* d = getSelectedDevice(); if (checkWritableTarget(d, TRUE)) { g_dlgTarget=*d; CreateWindowExW(WS_EX_DLGMODALFRAME, L"ScsiHasiLlDlg", L"LOW-LEVEL FORMAT (00 / 04)", WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE, 260, 220, 475, 238, hwnd, NULL, GetModuleHandleW(NULL), NULL); } }
        else if (id == IDC_BACKUP_BTN) { ScsiDevice* d = getSelectedDevice(); if (d && d->physDrive>=0 && d->sizeBytes>0) { wchar_t op[MAX_PATH]; swprintf(op, MAX_PATH, L"%s_PhysicalDrive%d.img", d->vendor[0]?d->vendor:L"SCSI", d->physDrive); OPENFILENAMEW ofn={sizeof(ofn)}; ofn.hwndOwner=hwnd; ofn.lpstrFilter=L"Raw Image (*.img)\0*.img\0BlueSCSI (*.hda)\0*.hda\0All (*.*)\0*.*\0"; ofn.lpstrFile=op; ofn.nMaxFile=MAX_PATH; ofn.lpstrDefExt=L"img"; ofn.Flags=OFN_OVERWRITEPROMPT; if (GetSaveFileNameW(&ofn)) { WorkerArgs* wa=(WorkerArgs*)calloc(1,sizeof(WorkerArgs)); wa->mode=2; wa->dev=*d; wcscpy(wa->filePath,op); setBusy(TRUE,TRUE); setStatus(tr(L"Starte Backup...",L"Starting backup...")); CloseHandle(CreateThread(NULL,0,workerThreadProc,wa,0,NULL)); } } }
        else if (id == IDC_RESTORE_BTN) { ScsiDevice* d = getSelectedDevice(); if (checkWritableTarget(d, FALSE)) { wchar_t ip[MAX_PATH]={0}; OPENFILENAMEW ofn={sizeof(ofn)}; ofn.hwndOwner=hwnd; ofn.lpstrFilter=L"SCSI Images (*.img;*.hda;*.iso)\0*.img;*.hda;*.iso\0All (*.*)\0*.*\0"; ofn.lpstrFile=ip; ofn.nMaxFile=MAX_PATH; ofn.Flags=OFN_FILEMUSTEXIST; if (GetOpenFileNameW(&ofn) && MessageBoxW(hwnd, tr(L"WARNUNG: Alle Daten werden überschrieben! Fortfahren?", L"WARNING: All data will be overwritten! Continue?"), L"1:1 Restore", MB_YESNO|MB_ICONWARNING)==IDYES) { WorkerArgs* wa=(WorkerArgs*)calloc(1,sizeof(WorkerArgs)); wa->mode=4; wa->dev=*d; wcscpy(wa->filePath,ip); setBusy(TRUE,TRUE); setStatus(tr(L"Schreibe 1:1 Image...",L"Writing 1:1 image...")); CloseHandle(CreateThread(NULL,0,workerThreadProc,wa,0,NULL)); } } }
        else if (id == IDC_SPEED_BTN) { ScsiDevice* d = getSelectedDevice(); if (!d && g_devCount == 0) { const wchar_t* dm = tr(L"Spinner-Test läuft (5 Sek.)...", L"Spinner test running (5 sec)..."); setBusy(TRUE, TRUE); setStatus(dm); startSpinner(dm); SetTimer(hwnd, 43, 5000, NULL); } else if (d && d->physDrive>=0) { WorkerArgs* wa=(WorkerArgs*)calloc(1,sizeof(WorkerArgs)); wa->mode=6; wa->dev=*d; setBusy(TRUE,FALSE); setStatus(tr(L"Messe Lesegeschwindigkeit...",L"Measuring read speed...")); CloseHandle(CreateThread(NULL,0,workerThreadProc,wa,0,NULL)); } }
        else if (id == IDM_TRAY_SHOW) { ShowWindow(hwnd, SW_SHOW); SetForegroundWindow(hwnd); }
        else if (id == IDM_TRAY_EXIT) DestroyWindow(hwnd);
    } else if (msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_MINIMIZE && g_trayMode) { ShowWindow(hwnd, SW_HIDE); return 0; }
    else if (msg == WM_TRAYICON && (lp == WM_LBUTTONDBLCLK || lp == WM_RBUTTONUP)) { ShowWindow(hwnd, SW_SHOW); SetForegroundWindow(hwnd); }
    else if (msg == WM_DESTROY) { Shell_NotifyIconW(NIM_DELETE, &nid); PostQuitMessage(0); }
    else return DefWindowProcW(hwnd, msg, wp, lp);
    return 0;
}
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmd, int nShow) {
    HANDLE hMutex = CreateMutexW(NULL, TRUE, L"Local\\SCSI_Hasi_SingleInstance_Mutex");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hEx = FindWindowW(L"ScsiHasiWinClass", NULL);
        if (hEx) { ShowWindow(hEx, SW_RESTORE); SetForegroundWindow(hEx); }
        return 0;
    }
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_TREEVIEW_CLASSES|ICC_PROGRESS_CLASS}; InitCommonControlsEx(&icc); loadSettings();
    g_icon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, 0); g_iconHeader = g_icon;
    g_iconBig = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 96, 96, 0);
    if (!g_icon) g_icon = LoadIconW(NULL, IDI_APPLICATION); if (!g_iconBig) g_iconBig = g_icon; if (!g_iconHeader) g_iconHeader = g_icon;
    const wchar_t* cls[] = {L"ScsiHasiWinClass", L"ScsiHasiPartDlg", L"ScsiHasiLlDlg", L"ScsiHasiSetDlg", L"ScsiHasiAboutDlg"};
    WNDPROC procs[] = {WndProc, PartDlgProc, LlFmtDlgProc, SettingsDlgProc, AboutDlgProc};
    for (int i=0; i<5; i++) { WNDCLASSW wc={0}; wc.lpfnWndProc=procs[i]; wc.hInstance=hInst; wc.hIcon=g_icon; wc.hCursor=LoadCursorW(NULL,IDC_ARROW); wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1); wc.lpszClassName=cls[i]; RegisterClassW(&wc); }
    g_hwnd = CreateWindowW(L"ScsiHasiWinClass", L"SCSI-Hasi — Universal SCSI Bus Manager (Windows XP–11)", WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_VISIBLE, 140, 110, 1020, 565, NULL, NULL, hInst, NULL);
    MSG msg; while (GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}
