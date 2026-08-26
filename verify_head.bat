@echo off
setlocal EnableExtensions EnableDelayedExpansion

cd /d "%~dp0"
if errorlevel 1 exit /b 1

set "MODE=%~1"
if "%MODE%"=="" set "MODE=quick"
if /i not "%MODE%"=="quick" if /i not "%MODE%"=="full" if /i not "%MODE%"=="visual" goto :usage

echo [Metroplex] Verifying the current HEAD with mandatory web-ui-release...
call build.bat test
if errorlevel 1 exit /b !errorlevel!

if not exist "out\verification\latest" mkdir "out\verification\latest"

echo [Metroplex] Running the deterministic playable-city state probe...
python3 scripts\verify_head.py --output out\verification\latest
if errorlevel 1 exit /b !errorlevel!

if /i "%MODE%"=="quick" goto :passed

echo [Metroplex] Capturing fixed-angle building visuals...
call scripts\capture_building_visuals.bat out\verification\latest\building_visuals --no-pause
if errorlevel 1 exit /b !errorlevel!

if /i "%MODE%"=="visual" goto :passed

echo [Metroplex] Running steady and synchronized-construction 50K benchmarks...
call scripts\benchmark_city_50000.bat --no-pause
if errorlevel 1 exit /b !errorlevel!

:passed
echo.
echo [Metroplex] Verification passed.
echo Summary: out\verification\latest\summary.json
echo Text:    out\verification\latest\summary.txt
exit /b 0

:usage
echo Usage: verify_head.bat [quick^|full^|visual]
echo   quick   Full build, Web UI verification, all CTests, and 50K state probe
echo   visual  quick plus fixed-angle noon/midnight building captures
echo   full    visual plus steady and construction-burst 50K benchmarks
exit /b 2
