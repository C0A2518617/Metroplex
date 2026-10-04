@echo off
setlocal
cd /d "%~dp0.."
if errorlevel 1 exit /b 1
python3 scripts\capture_road_matrix.py %*
exit /b %errorlevel%
