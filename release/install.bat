@echo off
rem Double-click to install. Optional: install.bat "path of the P4U2 folder"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup\install.ps1" %*
set "RC=%ERRORLEVEL%"
if not defined P4IM_NOPAUSE pause
exit /b %RC%
