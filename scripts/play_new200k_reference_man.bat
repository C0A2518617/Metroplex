@echo off
setlocal
call "%~dp0..\build.bat" build
if errorlevel 1 exit /b %errorlevel%
"%~dp0..\build\web-ui-release\bin\metroplex.exe" --play-city=new200k --npc-reference-man --npc-fast-shadows
exit /b %errorlevel%
