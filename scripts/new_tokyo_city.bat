@echo off
setlocal EnableExtensions
cd /d "%~dp0.."
if errorlevel 1 exit /b 1
call build.bat build
if errorlevel 1 exit /b %errorlevel%
echo [Metroplex] Creating Azuma, a Tokyo-inspired city using persistent roads and frontage parcels...
build\web-ui-release\bin\metroplex.exe --play-city=tokyo1m --flat-terrain %*
exit /b %errorlevel%
