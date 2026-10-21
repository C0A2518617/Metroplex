@echo off
setlocal EnableExtensions
cd /d "%~dp0.."
if errorlevel 1 exit /b 1
call build.bat build
if errorlevel 1 exit /b %errorlevel%
build\web-ui-release\bin\metroplex.exe --play-city=tokyo-sample --flat-terrain %*
exit /b %errorlevel%
