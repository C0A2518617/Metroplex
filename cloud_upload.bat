@echo off
call "%~dp0scripts\cloud_sync.bat" upload
set "RESULT=%ERRORLEVEL%"
echo.
pause
exit /b %RESULT%
