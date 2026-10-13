@echo off
setlocal
set "PYTHONUTF8=1"
python3 "%~dp0building_batch.py" %*
exit /b %errorlevel%
