@echo off
setlocal
call "%~dp0scripts\cloud_sync.bat" download "%~1"
set "RESULT=%ERRORLEVEL%"
echo.
pause
exit /b %RESULT%
