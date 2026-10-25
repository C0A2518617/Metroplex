@echo off
setlocal
cd /d "%~dp0.."
if not defined VSCMD_VER (
    call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
    if errorlevel 1 exit /b 1
)
cmake --preset web-ui-release -DMETROPLEX_ENABLE_RMLUI_CONSTRUCTION=ON -DMETROPLEX_WEB_UI_RUN_TESTS=OFF
if errorlevel 1 exit /b 1
cmake --build --preset web-ui-release --target metroplex_rmlui_capture
if errorlevel 1 exit /b 1
node scripts/check_city_status_mode.cjs
if errorlevel 1 exit /b 1
set "capture_output=%CD%\build\web-ui-release\ui-captures"
if not "%~1"=="" set "capture_output=%~1"
"%CD%\build\web-ui-release\bin\metroplex_rmlui_capture.exe" "%capture_output%" %2 %3
exit /b %errorlevel%
