@echo off
setlocal
chcp 65001 >nul
cd /d "%~dp0"
where python3 >nul 2>nul
if errorlevel 1 (
  echo [ERROR] python3 is required.
  exit /b 1
)
python3 "%~dp0workbench.py" %*
exit /b %errorlevel%
