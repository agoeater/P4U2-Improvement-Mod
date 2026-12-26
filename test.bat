@echo off
chcp 65001 >nul
rem アドレス探しの道具（Python）のテスト。ゲームは使いません。
cd /d "%~dp0"
set PYTHONUTF8=1
python -m unittest discover -s tools\tests -v
pause
