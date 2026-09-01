@echo off
setlocal EnableExtensions

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

set "CAPTURE_PATH=%~1"
if not defined CAPTURE_PATH set "CAPTURE_PATH=out\store_capture\metroplex_50k_store.bmp"
set "CAPTURE_VIEW=%~2"
if not defined CAPTURE_VIEW set "CAPTURE_VIEW=overview"
set "CAPTURE_HOUR=%~3"
if not defined CAPTURE_HOUR set "CAPTURE_HOUR=13"
if /i "%CAPTURE_VIEW%"=="night" if "%~3"=="" set "CAPTURE_HOUR=20.5"

call build.bat build
if errorlevel 1 exit /b %errorlevel%

echo [Metroplex] Capturing deterministic 50K product view...
build\web-ui-release\bin\metroplex.exe --play-city=50000 --flat-terrain --time-of-day=%CAPTURE_HOUR% --play-city-capture-view=%CAPTURE_VIEW% --play-city-capture="%CAPTURE_PATH%"
if errorlevel 1 exit /b %errorlevel%

if not exist "%CAPTURE_PATH%" (
  echo [ERROR] Metroplex exited without creating %CAPTURE_PATH%
  exit /b 1
)

echo [Metroplex] Product capture [%CAPTURE_VIEW%]: %CAPTURE_PATH%
exit /b 0
