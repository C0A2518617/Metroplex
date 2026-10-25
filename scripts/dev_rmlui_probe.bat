@echo off
setlocal
cd /d "%~dp0.."
if not defined VSCMD_VER (
    call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
    if errorlevel 1 exit /b 1
)
cmake --preset web-ui-release -DMETROPLEX_ENABLE_RMLUI_PROTOTYPE=ON -DMETROPLEX_WEB_UI_RUN_TESTS=OFF
if errorlevel 1 exit /b 1
cmake --build --preset web-ui-release --target metroplex_rmlui_probe
if errorlevel 1 exit /b 1
start "" "%CD%\build\web-ui-release\bin\metroplex_rmlui_probe.exe"
