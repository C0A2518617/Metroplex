@echo off
setlocal
if /i "%~1"=="--preview" (
    powershell.exe -NoProfile -File "%~dp0scripts\cleanup-metroplex.ps1" -Preview
    exit /b
)
powershell.exe -NoProfile -File "%~dp0scripts\cleanup-metroplex.ps1"
set "RESULT=%ERRORLEVEL%"
pause
exit /b %RESULT%
