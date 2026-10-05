@echo off
setlocal
if /I "%~1"=="upload" set "ACTION=upload"
if /I "%~1"=="download" set "ACTION=download"
if not defined ACTION goto usage
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0cloud_sync.ps1" -Action "%ACTION%"
exit /b %ERRORLEVEL%

:usage
echo Usage: scripts\cloud_sync.bat upload^|download
exit /b 2
