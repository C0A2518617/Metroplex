@echo off
setlocal
cd /d "%~dp0"
where python3 >nul 2>nul
if errorlevel 1 (
  echo Python 3 is required to run the benchmark launcher.
  pause
  exit /b 1
)
python3 -X utf8 -B scripts\metroplex_benchmark.py
if errorlevel 1 pause
