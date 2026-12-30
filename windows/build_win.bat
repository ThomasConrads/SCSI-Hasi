@echo off
title Building SCSI-Hasi.exe (Windows XP - Windows 11)
cd /d "%~dp0"
where windres >nul 2>nul && windres resource.rc -O coff -o resource.res
where gcc >nul 2>nul && (
    if exist resource.res (
        gcc -O2 -Wall -municode -D_WIN32_WINNT=0x0501 scsi_hasi_win.c resource.res -o SCSI-Hasi.exe -mwindows -lcomctl32 -lcomdlg32 -lsetupapi -lshell32
    ) else (
        gcc -O2 -Wall -municode -D_WIN32_WINNT=0x0501 scsi_hasi_win.c -o SCSI-Hasi.exe -mwindows -lcomctl32 -lcomdlg32 -lsetupapi -lshell32
    )
    echo Fertig! Standalone SCSI-Hasi.exe (XP bis Windows 11) wurde gebaut!
    pause
    exit /b 0
)
where cl >nul 2>nul && (
    rc /fo resource.res resource.rc
    cl /O2 /D_UNICODE /DUNICODE /D_WIN32_WINNT=0x0501 scsi_hasi_win.c resource.res /Fe:SCSI-Hasi.exe user32.lib gdi32.lib comctl32.lib comdlg32.lib setupapi.lib shell32.lib advapi32.lib /link /SUBSYSTEM:WINDOWS,5.01
    echo Fertig! Standalone SCSI-Hasi.exe (XP bis Windows 11) wurde gebaut!
    pause
    exit /b 0
)
echo Bitte MinGW-w64 (gcc) oder Visual Studio Build Tools (cl) installieren!
pause
