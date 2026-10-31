@echo off
setlocal
if /I "%~1"=="upload" set "ACTION=upload"
if /I "%~1"=="download" set "ACTION=download"
if not defined ACTION goto usage
if "%~2"=="" goto run
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0cloud_sync.ps1" -Action "%ACTION%" -Branch "%~2"
exit /b %ERRORLEVEL%

:run
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0cloud_sync.ps1" -Action "%ACTION%"
exit /b %ERRORLEVEL%

:usage
echo Usage: scripts\cloud_sync.bat upload^|download [branch]
exit /b 2
