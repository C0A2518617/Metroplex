@echo off
setlocal
cd /d "%~dp0.."
if /i "%~1"=="--build" goto build
if exist "build\web-ui-release\bin\metroplex_rmlui_capture.exe" goto launch
:build
if not defined VSCMD_VER (
    call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
    if errorlevel 1 goto failed
)
cmake --preset web-ui-release -DMETROPLEX_ENABLE_RMLUI_CONSTRUCTION=ON -DMETROPLEX_WEB_UI_RUN_TESTS=OFF
if errorlevel 1 goto failed
cmake --build --preset web-ui-release --target metroplex_rmlui_capture
if errorlevel 1 goto failed
:launch
start "Metroplex UI Playground" /d "%CD%\build\web-ui-release\bin" "%CD%\build\web-ui-release\bin\metroplex_rmlui_capture.exe" --play
exit /b 0
:failed
echo UI playground build failed.
pause
exit /b 1
