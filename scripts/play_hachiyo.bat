@echo off
cd /d "%~dp0.."
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0hachiyo.ps1" -Mode Play %*
if errorlevel 1 pause
