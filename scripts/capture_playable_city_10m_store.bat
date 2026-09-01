@echo off
setlocal EnableExtensions

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

set "CAPTURE_DIR=%~1"
if not defined CAPTURE_DIR set "CAPTURE_DIR=out\store_capture\suite_10m_megaregion_candidate"
set "CAPTURE_SEED_ARG="
if not "%~2"=="" set "CAPTURE_SEED_ARG=--seed=%~2"

call build.bat build
if errorlevel 1 exit /b %errorlevel%

echo [Metroplex] Capturing deterministic 10M megaregion lead...
build\web-ui-release\bin\metroplex.exe --play-city=10000000 %CAPTURE_SEED_ARG% --flat-terrain --time-of-day=16.25 --play-city-capture-view=hero --play-city-capture="%CAPTURE_DIR%\metroplex_10m_steam_lead.bmp"
if errorlevel 1 exit /b 1
if not exist "%CAPTURE_DIR%\metroplex_10m_steam_lead.bmp" (
  echo [ERROR] Metroplex exited without creating the 10M Steam lead capture.
  exit /b 1
)

echo [Metroplex] Capturing deterministic 10M overview QA reference...
build\web-ui-release\bin\metroplex.exe --play-city=10000000 %CAPTURE_SEED_ARG% --flat-terrain --time-of-day=14.5 --play-city-capture-view=overview --play-city-capture="%CAPTURE_DIR%\metroplex_10m_overview.bmp"
if errorlevel 1 exit /b 1
if not exist "%CAPTURE_DIR%\metroplex_10m_overview.bmp" (
  echo [ERROR] Metroplex exited without creating the 10M overview capture.
  exit /b 1
)

echo [Metroplex] 10M product captures: %CAPTURE_DIR%
exit /b 0
