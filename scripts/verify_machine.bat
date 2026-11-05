@echo off
rem Verification pack for a machine: tests, construction batteries, big city, logs, summary.md and a zip.
rem Usage: scripts\verify_machine.bat [--quick] [--skip-tests] [--bigcity-save PATH]
setlocal
cd /d "%~dp0.."
python3 -I scripts\verify_machine.py %*
if errorlevel 1 (
  echo.
  echo verify_machine failed. See the messages above.
) else (
  echo.
  echo Finished. Share the zip printed above, or the folder in OneDrive\Metroplex\records.
)
pause
