@echo off
setlocal
set "PYTHONUTF8=1"
set "PYTHONDONTWRITEBYTECODE=1"
call python3 "%~dp0scripts\dev.py" %*
exit /b %errorlevel%
