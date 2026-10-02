@echo off
setlocal EnableExtensions
rem Same six camera positions as capture_city_new200k.bat, with reviews in the same bundle.
cd /d "%~dp0.."
if errorlevel 1 exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0capture_city_new200k.ps1" -Evaluate %*
exit /b %errorlevel%
