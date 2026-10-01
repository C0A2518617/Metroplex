@echo off
setlocal EnableExtensions
cd /d "%~dp0.."
call build.bat build
if errorlevel 1 exit /b %errorlevel%
build\web-ui-release\bin\metroplex.exe --play-city=new200k %*
exit /b %errorlevel%
