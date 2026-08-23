@echo off
setlocal
cd /d "%~dp0.."

set "METROPLEX_EXE=build\web-ui-release\bin\metroplex.exe"
set "RESULT_DIR=out\city_50000"

if not exist "%METROPLEX_EXE%" (
    echo [ERROR] %METROPLEX_EXE% was not found.
    echo Build the mandatory web-ui-release configuration first.
    exit /b 2
)

if not exist "%RESULT_DIR%" mkdir "%RESULT_DIR%"

echo [1/2] 50,000 population steady city: 1,024 properties and road grid
"%METROPLEX_EXE%" --benchmark-city=50000 --perf-scenario=city50k --perf-capture="%RESULT_DIR%\steady.txt" --perf-warmup=60 --perf-frames=300 --flat-terrain
if errorlevel 1 exit /b %errorlevel%
type "%RESULT_DIR%\steady.txt"

echo.
echo [2/2] Same city during a synchronized construction burst
"%METROPLEX_EXE%" --benchmark-city=50000 --benchmark-city-build-burst --perf-scenario=city50k-burst --perf-capture="%RESULT_DIR%\construction_burst.txt" --perf-warmup=60 --perf-frames=300 --flat-terrain
if errorlevel 1 exit /b %errorlevel%
type "%RESULT_DIR%\construction_burst.txt"

echo.
echo Results: %RESULT_DIR%\steady.txt
echo          %RESULT_DIR%\construction_burst.txt
if /i not "%~1"=="--no-pause" pause
