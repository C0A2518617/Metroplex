@echo off
setlocal
cd /d "%~dp0.."

set "METROPLEX_EXE=build\web-ui-release\bin\metroplex.exe"
set "RESULT_DIR=out\building_visuals"
if not "%~1"=="" if /i not "%~1"=="--no-pause" set "RESULT_DIR=%~1"

if not exist "%METROPLEX_EXE%" (
    echo [ERROR] %METROPLEX_EXE% was not found.
    echo Build the mandatory web-ui-release configuration first.
    exit /b 2
)

if not exist "%RESULT_DIR%" mkdir "%RESULT_DIR%"

echo Capturing all 30 growable buildings from a 45 degree yaw / 45 degree pitch...
"%METROPLEX_EXE%" --building-visual-capture="%RESULT_DIR%"
if errorlevel 1 exit /b %errorlevel%

echo.
type "%RESULT_DIR%\building_visual_capture.txt"
echo.
echo Midnight: %RESULT_DIR%\buildings_0000.bmp
echo Noon:     %RESULT_DIR%\buildings_1200.bmp
echo Metadata: %RESULT_DIR%\building_visual_capture.txt

if /i not "%~1"=="--no-pause" if /i not "%~2"=="--no-pause" pause
