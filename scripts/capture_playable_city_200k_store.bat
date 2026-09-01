@echo off
setlocal EnableExtensions

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

set "CAPTURE_DIR=%~1"
if not defined CAPTURE_DIR set "CAPTURE_DIR=out\store_capture\suite_200k_store_candidate"
set "CAPTURE_SEED_ARG="
if not "%~2"=="" set "CAPTURE_SEED_ARG=--seed=%~2"

call build.bat build
if errorlevel 1 exit /b %errorlevel%

echo [Metroplex] Capturing deterministic 200K regional-city hero...
build\web-ui-release\bin\metroplex.exe --play-city=200000 %CAPTURE_SEED_ARG% --flat-terrain --time-of-day=13.75 --play-city-capture-view=hero --play-city-capture="%CAPTURE_DIR%\metroplex_200k_city.bmp"
if errorlevel 1 exit /b 1
if not exist "%CAPTURE_DIR%\metroplex_200k_city.bmp" (
  echo [ERROR] Metroplex exited without creating the 200K store capture.
  exit /b 1
)

echo [Metroplex] Capturing deterministic 200K overview QA reference...
build\web-ui-release\bin\metroplex.exe --play-city=200000 %CAPTURE_SEED_ARG% --flat-terrain --time-of-day=14.5 --play-city-capture-view=overview --play-city-capture="%CAPTURE_DIR%\metroplex_200k_overview.bmp"
if errorlevel 1 exit /b 1
if not exist "%CAPTURE_DIR%\metroplex_200k_overview.bmp" (
  echo [ERROR] Metroplex exited without creating the 200K overview capture.
  exit /b 1
)

echo [Metroplex] 200K product captures: %CAPTURE_DIR%
exit /b 0
