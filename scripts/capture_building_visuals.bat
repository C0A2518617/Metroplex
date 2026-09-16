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

echo Capturing the 44-building overview plus eighty-six detail pages...
echo Camera: 45 degree yaw / 45 degree pitch. Times: 00:00 and 12:00.
echo Pages 16-21: rear views at 225 degree yaw.
echo Pages 22-52: urban P1 front views. Pages 53-83: matching rear views.
echo Pages 84-86: reference workshop and roof terrace rear checks.
"%METROPLEX_EXE%" --building-visual-capture="%RESULT_DIR%"
if errorlevel 1 exit /b %errorlevel%

echo.
type "%RESULT_DIR%\building_visual_capture.txt"
echo.
echo Midnight: %RESULT_DIR%\buildings_0000.bmp
echo Noon:     %RESULT_DIR%\buildings_1200.bmp
echo Details:  %RESULT_DIR%\buildings_page_01_*.bmp through buildings_page_86_*.bmp
echo Metadata: %RESULT_DIR%\building_visual_capture.txt

if /i not "%~1"=="--no-pause" if /i not "%~2"=="--no-pause" pause
