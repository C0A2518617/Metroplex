@echo off
setlocal EnableExtensions EnableDelayedExpansion

cd /d "%~dp0.."
if errorlevel 1 exit /b 1

set "ACTION=%~1"
if "%ACTION%"=="" set "ACTION=play"

if /i not "%ACTION%"=="play" if /i not "%ACTION%"=="probe" if /i not "%ACTION%"=="build" if /i not "%ACTION%"=="test" goto :usage

where cmake >nul 2>nul
if errorlevel 1 (
  echo ERROR: cmake was not found in PATH.
  exit /b 1
)

where cl >nul 2>nul
if errorlevel 1 call :setup_msvc
if errorlevel 1 exit /b 1

echo [Metroplex] Configuring WebView2 development build...
cmake --preset web-ui
if errorlevel 1 exit /b 1

echo [Metroplex] Building WebView2 game and probe...
cmake --build --preset web-ui
if errorlevel 1 exit /b 1

echo [Metroplex] Verifying staged Web UI and semantic icon atlas...
python3 scripts\verify_web_ui.py --build-dir build\web-ui
if errorlevel 1 exit /b 1

if /i "%ACTION%"=="build" exit /b 0

if /i "%ACTION%"=="test" (
  echo [Metroplex] Building test executables...
  cmake --build --preset web-ui --target metroplex_tests metroplex_core_simulation_tests metroplex_building_benchmark metroplex_benchmark metroplex_shipping_probe
  if errorlevel 1 exit /b 1
  ctest --test-dir build\web-ui --output-on-failure
  exit /b !errorlevel!
)

if /i "%ACTION%"=="probe" (
  echo [Metroplex] Starting isolated WebView2 UI probe...
  build\web-ui\bin\metroplex_web_ui_probe.exe
  exit /b !errorlevel!
)

echo [Metroplex] Starting the playable WebView2 HUD. Ctrl+F10 toggles native UI.
build\web-ui\bin\metroplex.exe --web-ui
exit /b %errorlevel%

:setup_msvc
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo ERROR: MSVC is not active and vswhere.exe was not found.
  echo Install Visual Studio 2022 Build Tools with Desktop development with C++.
  exit /b 1
)

set "VSINSTALL="
for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%I"
if not defined VSINSTALL (
  echo ERROR: A Visual Studio installation with the C++ toolchain was not found.
  exit /b 1
)

call "!VSINSTALL!\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
if errorlevel 1 (
  echo ERROR: Could not initialize the Visual Studio developer environment.
  exit /b 1
)
exit /b 0

:usage
echo Usage: scripts\dev_web_ui.bat [play^|probe^|build^|test]
echo   play   Configure, build, verify, and run metroplex.exe --web-ui ^(default^)
echo   probe  Configure, build, verify, and run the isolated UI probe
echo   build  Configure, build, and verify without launching
echo   test   Configure, build, verify, and run all CTest tests
exit /b 2
