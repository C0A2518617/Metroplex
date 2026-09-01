@echo off
setlocal EnableExtensions

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

call build.bat build
if errorlevel 1 exit /b %errorlevel%

echo [Metroplex] Starting the deterministic 200,000-person regional city...
build\web-ui-release\bin\metroplex.exe --play-city=200000 --flat-terrain %*
exit /b %errorlevel%
