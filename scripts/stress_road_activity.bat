@echo off
setlocal
cd /d "%~dp0.."
if errorlevel 1 exit /b 1
if /i not "%~1"=="--skip-build" (
    call build.bat build
    if errorlevel 1 exit /b 1
)
rem Validate at emission, worker completion, and merge without repairing bytes.
set "METROPLEX_DIAGNOSE_ACTOR_GEOMETRY=1"
build\web-ui-release\bin\metroplex_async_road_activity_tests.exe --terrain-parity-stress-only
exit /b %errorlevel%
