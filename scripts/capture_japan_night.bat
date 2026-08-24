@echo off
setlocal
set "REPO_ROOT=%~dp0.."
set "CAPTURE_DIR=%~1"
if "%CAPTURE_DIR%"=="" set "CAPTURE_DIR=%REPO_ROOT%\out\japan-night-capture"
set "METROPLEX_EXE=%REPO_ROOT%\build\web-ui-release\bin\metroplex.exe"

if not exist "%METROPLEX_EXE%" (
  echo Metroplex executable not found: "%METROPLEX_EXE%"
  echo Build the web-ui-release preset first.
  exit /b 2
)

"%METROPLEX_EXE%" --japan-night-capture="%CAPTURE_DIR%"
set "EXIT_CODE=%ERRORLEVEL%"
if not "%EXIT_CODE%"=="0" exit /b %EXIT_CODE%

python3 "%REPO_ROOT%\scripts\convert_capture_png.py" ^
  "%CAPTURE_DIR%\japan_night_store.bmp" ^
  "%CAPTURE_DIR%\japan_night_store.png"
set "EXIT_CODE=%ERRORLEVEL%"
if not "%EXIT_CODE%"=="0" exit /b %EXIT_CODE%
echo store_file=japan_night_store.png>>"%CAPTURE_DIR%\japan_night_capture.txt"

echo Japan night capture written to "%CAPTURE_DIR%"
if /I not "%~2"=="--no-pause" pause
exit /b 0
