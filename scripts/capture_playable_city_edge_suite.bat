@echo off
setlocal EnableExtensions

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

set "CAPTURE_DIR=%~1"
if not defined CAPTURE_DIR set "CAPTURE_DIR=out\store_capture\edge_suite"
set "CAPTURE_SEED_ARG="
if not "%~2"=="" set "CAPTURE_SEED_ARG=--seed=%~2"

call build.bat build
if errorlevel 1 exit /b %errorlevel%

for %%V in (edge_south edge_north edge_west edge_east) do (
  echo [Metroplex] Capturing deterministic 50K %%V QA view...
  build\web-ui-release\bin\metroplex.exe --play-city=50000 %CAPTURE_SEED_ARG% --flat-terrain --time-of-day=14.5 --play-city-capture-view=%%V --play-city-capture="%CAPTURE_DIR%\metroplex_50k_%%V.bmp"
  if errorlevel 1 exit /b 1
  if not exist "%CAPTURE_DIR%\metroplex_50k_%%V.bmp" (
    echo [ERROR] Metroplex exited without creating the %%V capture.
    exit /b 1
  )
)

echo [Metroplex] Boundary QA suite: %CAPTURE_DIR%
exit /b 0
