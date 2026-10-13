@echo off
setlocal
set "PYTHONUTF8=1"
python3 "%~dp0building_loop.py" %*
exit /b %errorlevel%
