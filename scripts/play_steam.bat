@echo off
setlocal
set "STEAM_DEV=%~dp0..\build\web-ui-release\steam-dev"
set "STEAM_GAME=%~dp0..\build\web-ui-release\bin\metroplex.exe"
if not exist "%STEAM_DEV%\steam_appid.txt" (
  echo Build web-ui-release with METROPLEX_ENABLE_STEAM=ON first.
  exit /b 1
)
if not exist "%~dp0..\build\web-ui-release\bin\steam_api64.dll" exit /b 1
if not exist "%STEAM_GAME%" exit /b 1
pushd "%STEAM_DEV%"
"%STEAM_GAME%" --steam
set "STEAM_EXIT=%errorlevel%"
popd
exit /b %STEAM_EXIT%
