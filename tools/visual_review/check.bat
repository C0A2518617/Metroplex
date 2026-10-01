@echo off
setlocal
set "PYTHONUTF8=1"
set "PYTHONDONTWRITEBYTECODE=1"
python3 "%~dp0check.py" %*
exit /b %errorlevel%
