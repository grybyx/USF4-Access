@echo off
rem USF4Access: Protokolle und Einstellungen als ZIP auf den Desktop legen.
setlocal
cd /d "%~dp0"
for /f %%i in ('powershell -NoProfile -Command "Get-Date -Format yyyy-MM-dd_HH-mm-ss"') do set "STAMP=%%i"
set "TMPD=%TEMP%\USF4Access_Daten_%STAMP%"
if exist "%TMPD%" rmdir /s /q "%TMPD%"
mkdir "%TMPD%"
if exist "USF4Access\*.log" copy /y "USF4Access\*.log" "%TMPD%\" >nul
if exist "USF4Access\*.ini" copy /y "USF4Access\*.ini" "%TMPD%\" >nul
if exist "USF4Access\*.txt" copy /y "USF4Access\*.txt" "%TMPD%\" >nul
if exist "USF4Access\Protokolle" xcopy /e /i /y /q "USF4Access\Protokolle" "%TMPD%\Protokolle" >nul
if exist "%LOCALAPPDATA%\USF4Access" xcopy /e /i /y /q "%LOCALAPPDATA%\USF4Access" "%TMPD%\LocalAppData" >nul
dir /b > "%TMPD%\spielordner.txt" 2>nul
if exist "%LOCALAPPDATA%\CrashDumps" (
  for %%f in ("%LOCALAPPDATA%\CrashDumps\SSFIV*.dmp") do copy /y "%%f" "%TMPD%\" >nul
)
if exist "%LOCALAPPDATA%\Microsoft\Windows\WER\ReportArchive" (
  for /d %%d in ("%LOCALAPPDATA%\Microsoft\Windows\WER\ReportArchive\AppCrash_SSFIV*") do xcopy /e /i /y /q "%%d" "%TMPD%\WER\%%~nxd" >nul
)
set "ZIP=%USERPROFILE%\Desktop\USF4Access_Daten_%STAMP%.zip"
for /f "usebackq delims=" %%d in (`powershell -NoProfile -Command "[Environment]::GetFolderPath('Desktop')"`) do set "ZIP=%%d\USF4Access_Daten_%STAMP%.zip"
powershell -NoProfile -Command "Compress-Archive -Path '%TMPD%\*' -DestinationPath '%ZIP%' -Force"
rmdir /s /q "%TMPD%"
if exist "%ZIP%" (
  echo Fertig. Die Datei USF4Access_Daten_%STAMP%.zip liegt auf dem Desktop.
) else (
  echo Die ZIP-Datei konnte nicht erstellt werden.
)
pause
