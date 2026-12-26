@echo off
chcp 65001 >nul
rem アドレス探しの道具。例: probe.bat attach / probe.bat scan i32 11000 / probe.bat next eq 9500
cd /d "%~dp0"
set PYTHONUTF8=1
python tools\p4u2_probe.py %*
