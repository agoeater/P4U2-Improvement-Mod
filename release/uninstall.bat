@echo off
rem Double-click to uninstall. Optional: uninstall.bat "path of the P4U2 folder"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup\uninstall.ps1" %*
set "RC=%ERRORLEVEL%"
if not defined P4IM_NOPAUSE pause
exit /b %RC%
