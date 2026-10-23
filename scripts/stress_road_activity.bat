@echo off
setlocal
cd /d "%~dp0.."
if errorlevel 1 exit /b 1
set "skip_build=0"
set "stress_mode=isolated"
for %%A in (%*) do (
    if /i "%%~A"=="--skip-build" set "skip_build=1"
    if /i "%%~A"=="--full-sequence" set "stress_mode=sequence"
    if /i "%%~A"=="--suite" set "stress_mode=suite"
)
if "%skip_build%"=="0" (
    call build.bat build
    if errorlevel 1 exit /b 1
)
rem Match the historical no-argument run, including all preceding tests in
rem the same process, without the staging probes changing its allocation path.
set "METROPLEX_ACTOR_PARITY_STRESS=1"
if not "%stress_mode%"=="isolated" (
    set "METROPLEX_DIAGNOSE_ACTOR_GEOMETRY="
    set "METROPLEX_ACTOR_GEOMETRY_WORKERS="
    set "METROPLEX_ACTOR_GEOMETRY_WATCH_WORKER="
    set "METROPLEX_ACTOR_GEOMETRY_WATCH_VERTEX="
)
if "%stress_mode%"=="suite" (
    ctest --test-dir build\web-ui-release -C Release --output-on-failure -j1
    exit /b
)
if "%stress_mode%"=="sequence" (
    build\web-ui-release\bin\metroplex_async_road_activity_tests.exe
    exit /b
)
rem Isolated staging probes validate emission, worker completion, and merge.
set "METROPLEX_DIAGNOSE_ACTOR_GEOMETRY=1"
build\web-ui-release\bin\metroplex_async_road_activity_tests.exe --terrain-parity-stress-only
exit /b %errorlevel%
