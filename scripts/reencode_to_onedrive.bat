@echo off
setlocal

set "SCRIPT_DIR=%~dp0"

powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%SCRIPT_DIR%reencode_to_onedrive.ps1"
set "EXIT_CODE=%ERRORLEVEL%"

echo.
if not "%EXIT_CODE%"=="0" (
  echo Re-encoding failed. Exit code: %EXIT_CODE%
) else (
  echo Finished.
)

pause
exit /b %EXIT_CODE%
