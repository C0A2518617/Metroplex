@echo off
setlocal EnableExtensions

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

set "CAPTURE_PATH=%~1"
if not defined CAPTURE_PATH set "CAPTURE_PATH=out\store_capture\suite_200k_ui\metroplex_200k_ui.png"

call build.bat build
if errorlevel 1 exit /b %errorlevel%

echo [Metroplex] Capturing the fullscreen 200K city with the product UI...
build\web-ui-release\bin\metroplex.exe --play-city=200000 --flat-terrain --time-of-day=13.75 --borderless --ui-screenshot="%CAPTURE_PATH%"
if errorlevel 1 exit /b %errorlevel%
if not exist "%CAPTURE_PATH%" (
  echo [ERROR] Metroplex exited without creating the UI screenshot.
  exit /b 1
)

echo [Metroplex] UI screenshot: %CAPTURE_PATH%
exit /b 0
