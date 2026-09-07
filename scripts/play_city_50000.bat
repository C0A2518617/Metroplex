@echo off
setlocal EnableExtensions EnableDelayedExpansion

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

where cmake >nul 2>nul
if errorlevel 1 (
  echo ERROR: cmake was not found in PATH.
  exit /b 1
)

where python3 >nul 2>nul
if errorlevel 1 (
  echo ERROR: python3 was not found in PATH.
  exit /b 1
)

where cl >nul 2>nul
if errorlevel 1 call :setup_msvc
if errorlevel 1 exit /b 1

echo [Metroplex] Configuring mandatory WebView2 Release build...
cmake --preset web-ui-release
if errorlevel 1 exit /b 1

echo [Metroplex] Building the playable game...
cmake --build --preset web-ui-release
if errorlevel 1 exit /b 1

echo [Metroplex] Verifying staged Web UI...
python3 scripts\verify_web_ui.py --build-dir build\web-ui-release
if errorlevel 1 exit /b 1

echo [Metroplex] Starting the 50,000-person visual and construction sandbox...
echo [Metroplex] Use build.bat run to test the empty-city Demo 1 game loop.
build\web-ui-release\bin\metroplex.exe --play-city=50000 --flat-terrain %*
exit /b %errorlevel%

:setup_msvc
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo ERROR: MSVC is not active and vswhere.exe was not found.
  exit /b 1
)

set "VSINSTALL="
for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%I"
if not defined VSINSTALL (
  echo ERROR: Visual Studio C++ Build Tools were not found.
  exit /b 1
)

call "!VSINSTALL!\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
exit /b %errorlevel%
