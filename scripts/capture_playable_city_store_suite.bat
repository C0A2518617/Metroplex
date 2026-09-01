@echo off
setlocal EnableExtensions

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

set "CAPTURE_DIR=%~1"
if not defined CAPTURE_DIR set "CAPTURE_DIR=out\store_capture\suite"
set "CAPTURE_SEED_ARG="
if not "%~2"=="" set "CAPTURE_SEED_ARG=--seed=%~2"

call build.bat build
if errorlevel 1 exit /b %errorlevel%

for %%V in (overview station residential industrial rail) do (
  echo [Metroplex] Capturing deterministic 50K %%V view...
  build\web-ui-release\bin\metroplex.exe --play-city=50000 %CAPTURE_SEED_ARG% --flat-terrain --time-of-day=14.5 --play-city-capture-view=%%V --play-city-capture="%CAPTURE_DIR%\metroplex_50k_%%V.bmp"
  if errorlevel 1 exit /b 1
  if not exist "%CAPTURE_DIR%\metroplex_50k_%%V.bmp" (
    echo [ERROR] Metroplex exited without creating the %%V capture.
    exit /b 1
  )
)

echo [Metroplex] Capturing deterministic 50K hero view...
build\web-ui-release\bin\metroplex.exe --play-city=50000 %CAPTURE_SEED_ARG% --flat-terrain --time-of-day=13.25 --play-city-capture-view=hero --play-city-capture="%CAPTURE_DIR%\metroplex_50k_hero.bmp"
if errorlevel 1 exit /b 1
if not exist "%CAPTURE_DIR%\metroplex_50k_hero.bmp" (
  echo [ERROR] Metroplex exited without creating the hero capture.
  exit /b 1
)

echo [Metroplex] Capturing deterministic 50K night view...
build\web-ui-release\bin\metroplex.exe --play-city=50000 %CAPTURE_SEED_ARG% --flat-terrain --time-of-day=20.5 --play-city-capture-view=night --play-city-capture="%CAPTURE_DIR%\metroplex_50k_night.bmp"
if errorlevel 1 exit /b 1
if not exist "%CAPTURE_DIR%\metroplex_50k_night.bmp" (
  echo [ERROR] Metroplex exited without creating the night capture.
  exit /b 1
)

echo [Metroplex] Product capture suite: %CAPTURE_DIR%
exit /b 0
