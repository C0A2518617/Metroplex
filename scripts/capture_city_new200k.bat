@echo off
setlocal EnableExtensions
rem Shared six HUD-eye camera positions; one timestamped output bundle.
cd /d "%~dp0.."
if errorlevel 1 exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0capture_city_new200k.ps1" %*
exit /b %errorlevel%
