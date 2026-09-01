@echo off
setlocal EnableExtensions

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

set "METROPLEX_EXE=build\web-ui-release\bin\metroplex.exe"
set "RESULT_DIR=out\city_200000"

if not exist "%METROPLEX_EXE%" (
  echo [ERROR] %METROPLEX_EXE% was not found.
  echo Build the mandatory web-ui-release configuration first.
  exit /b 2
)
if not exist "%RESULT_DIR%" mkdir "%RESULT_DIR%"

echo [Metroplex] Measuring the deterministic 200K regional city...
"%METROPLEX_EXE%" --play-city=200000 --perf-scenario=city200k --perf-capture="%RESULT_DIR%\steady.txt" --perf-warmup=600 --perf-frames=600 --flat-terrain
if errorlevel 1 exit /b %errorlevel%

python3 scripts\verify_city_200000.py "%RESULT_DIR%\steady.txt"
if errorlevel 1 exit /b %errorlevel%

type "%RESULT_DIR%\steady.txt"
echo.
echo [Metroplex] 200K result: %RESULT_DIR%\steady.txt
if /i not "%~1"=="--no-pause" pause
exit /b 0
