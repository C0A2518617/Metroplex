@echo off
setlocal EnableExtensions EnableDelayedExpansion
rem MSVC /showIncludes and Ninja must use the same encoding, including when
rem dev_check.py starts this batch without inheriting the caller's console.
chcp 65001 >nul

cd /d "%~dp0"
if errorlevel 1 exit /b 1

set "ACTION=%~1"
if "%ACTION%"=="" set "ACTION=build"
if /i "%ACTION%"=="play" set "ACTION=run"

if /i not "%ACTION%"=="verify-release" if /i not "%ACTION%"=="certify-lod" if /i not "%ACTION%"=="build" if /i not "%ACTION%"=="test" if /i not "%ACTION%"=="test-fast" if /i not "%ACTION%"=="test-related" if /i not "%ACTION%"=="run" if /i not "%ACTION%"=="clean" if /i not "%ACTION%"=="rebuild" goto :usage

where python3 >nul 2>nul
if errorlevel 1 (
  echo [ERROR] python3 was not found in PATH.
  exit /b 1
)

rem The Developer Command Prompt supplies cl, and also cmake/ninja on machines
rem that only have them through Visual Studio.
where cl >nul 2>nul
if errorlevel 1 call :setup_msvc
if errorlevel 1 exit /b 1

where cmake >nul 2>nul
if errorlevel 1 (
  echo [ERROR] cmake was not found in PATH.
  exit /b 1
)

if /i "%ACTION%"=="clean" goto :clean_only

rem Ninja regenerates when CMake inputs or CONFIGURE_DEPENDS glob membership
rem changes. Reapply the preset only for an unconfigured tree or preset edits.
call python3 scripts\preset_fingerprint.py check
if errorlevel 1 (
  echo [Metroplex] Configuring the mandatory web-ui-release preset...
  cmake --preset web-ui-release
  if errorlevel 1 exit /b !errorlevel!
  call python3 scripts\preset_fingerprint.py write
  if errorlevel 1 exit /b !errorlevel!
)

if /i "%ACTION%"=="rebuild" (
  echo [Metroplex] Cleaning configured web-ui-release targets...
  cmake --build build\web-ui-release --config Release --target clean
  if errorlevel 1 exit /b !errorlevel!
)

rem Tier runs build only the executables their selected tests launch.
if /i "%ACTION%"=="test-fast" goto :tier_tests
if /i "%ACTION%"=="test-related" goto :tier_tests

rem Daily work compiles only the product. Regression executables and the GPU
rem acceptance matrix are explicit operations; runtime proof checks still reject
rem a certificate invalidated by a newly linked executable or shader.
set "BUILD_TARGETS=--target metroplex"
if /i "%ACTION%"=="test" set "BUILD_TARGETS="
if /i "%ACTION%"=="verify-release" set "BUILD_TARGETS="
if /i "%ACTION%"=="certify-lod" set "BUILD_TARGETS=--target metroplex metroplex_lod_bake_probe"
echo [Metroplex] Building %ACTION% targets...
if not defined CMAKE_BUILD_PARALLEL_LEVEL set "CMAKE_BUILD_PARALLEL_LEVEL=3"
cmake --build build\web-ui-release --config Release %BUILD_TARGETS% --parallel %CMAKE_BUILD_PARALLEL_LEVEL%
if errorlevel 1 exit /b !errorlevel!

if /i "%ACTION%"=="certify-lod" goto :certify_lod

echo [Metroplex] Verifying the staged Web UI...
call python3 scripts\verify_web_ui.py --build-dir build\web-ui-release
if errorlevel 1 exit /b !errorlevel!

if /i "%ACTION%"=="verify-release" goto :full_tests
if /i "%ACTION%"=="test" goto :full_tests

if /i "%ACTION%"=="run" goto :run_game

echo [Metroplex] web-ui-release product build passed.
exit /b 0

:tier_tests
rem Edit-loop subsets chosen by scripts\test_plan.py; `test` stays the gate.
set "TIER=fast"
set "TIER_MATCH="
if /i "%ACTION%"=="test-related" (
  set "TIER=related"
  if "%~2"=="" (
    echo [ERROR] test-related needs a name/label pattern, e.g. build.bat test-related terrain
    exit /b 1
  )
  set "TIER_MATCH=--match %~2"
)
for /f "delims=" %%C in ('where ctest') do if not defined CTEST_EXE set "CTEST_EXE=%%C"
for /f "delims=" %%C in ('where cmake') do if not defined CMAKE_EXE set "CMAKE_EXE=%%C"
if not defined CMAKE_BUILD_PARALLEL_LEVEL set "CMAKE_BUILD_PARALLEL_LEVEL=3"
call python3 scripts\run_test_tier.py !TIER! --build-dir build\web-ui-release --ctest "!CTEST_EXE!" --cmake "!CMAKE_EXE!" !TIER_MATCH!
exit /b !errorlevel!

:full_tests
(
  echo [Metroplex] Running the complete web-ui-release CTest suite...
  rem Tests run in parallel; DX12, startup and save-transfer tests are
  rem RUN_SERIAL in CMake and still execute alone. 6 jobs were measured on a
  rem 12-core / 14 GB machine; set CTEST_PARALLEL_LEVEL to override.
  if not defined CTEST_PARALLEL_LEVEL set "CTEST_PARALLEL_LEVEL=6"
  ctest --test-dir build\web-ui-release -C Release --output-on-failure -j !CTEST_PARALLEL_LEVEL!
  if errorlevel 1 exit /b !errorlevel!
)
if /i not "%ACTION%"=="verify-release" exit /b 0

:certify_lod
echo [Metroplex] Certifying LOD with the complete display-pixel matrix...
call python3 scripts\compile_lod_assets.py --build-dir build\web-ui-release
if errorlevel 1 exit /b !errorlevel!
call python3 scripts\verify_bc7_textures.py --runtime build\web-ui-release\bin
exit /b !errorlevel!

:run_game
if /i "%~2"=="new200k" (
  echo [Metroplex] Starting New 200K / Kawase...
  build\web-ui-release\bin\metroplex.exe --play-city=new200k
) else if /i "%~2"=="50000" (
  echo [Metroplex] Starting the prebuilt 50,000-person visual and construction sandbox...
  echo [Metroplex] Run build.bat run without a population to test New Game progression.
  build\web-ui-release\bin\metroplex.exe --play-city=50000 --flat-terrain
) else if /i "%~2"=="200000" (
  echo [Metroplex] Starting the playable 200,000-person regional city...
  build\web-ui-release\bin\metroplex.exe --play-city=200000 --flat-terrain
) else if /i "%~2"=="1000000" (
  echo [Metroplex] Starting the playable 1,000,000-person metropolis...
  build\web-ui-release\bin\metroplex.exe --play-city=1000000 --flat-terrain
) else if /i "%~2"=="10000000" (
  echo [Metroplex] Starting the playable 10,000,000-person megaregion...
  build\web-ui-release\bin\metroplex.exe --play-city=10000000 --flat-terrain
) else (
  echo [Metroplex] Starting Metroplex...
  build\web-ui-release\bin\metroplex.exe
)
exit /b %errorlevel%

:clean_only
if not exist "build\web-ui-release\CMakeCache.txt" (
  echo [Metroplex] build\web-ui-release is not configured; nothing to clean.
  exit /b 0
)
echo [Metroplex] Cleaning configured web-ui-release targets...
cmake --build build\web-ui-release --config Release --target clean
exit /b %errorlevel%

:setup_msvc
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo [ERROR] MSVC is not active and vswhere.exe was not found.
  exit /b 1
)
set "VSINSTALL="
for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%I"
if not defined VSINSTALL (
  echo [ERROR] Visual Studio C++ Build Tools were not found.
  exit /b 1
)
call "!VSINSTALL!\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
exit /b %errorlevel%

:usage
echo Usage: build.bat [build^|test^|certify-lod^|verify-release^|run^|clean^|rebuild] [new200k^|50000^|200000^|1000000^|10000000]
echo   build          Configure, build the product, and verify Web UI ^(default^)
echo   test           Build all targets, verify Web UI, and run every CTest
echo   test-fast      Build only the fast tier's test binaries and run it ^(edit loop^)
echo   test-related P Build and run only fast/unclassified tests matching P
echo   certify-lod    Build the product/probe and certify LOD ^(cached by content^)
echo   verify-release Full build, every CTest, LOD certification and BC7 checks
echo   run            Build and launch the normal game
echo   run new200k    Build and launch the geography-led New 200K / Kawase
echo   run 50000      Build and launch the prebuilt 50K visual/construction sandbox
echo   run 200000     Build and launch the playable 200,000-person regional city
echo   run 1000000    Build and launch the playable 1,000,000-person metropolis
echo   clean          Clean configured web-ui-release targets
echo   rebuild        Clean, rebuild the product, and verify Web UI
exit /b 2
