@echo off
call "%~dp0scripts\cloud_sync.bat" download
set "RESULT=%ERRORLEVEL%"
echo.
pause
exit /b %RESULT%
