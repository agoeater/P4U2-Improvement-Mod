@echo off
chcp 65001 >nul
setlocal
rem Usage: build.bat        Builds the 64-bit d3d9.dll (the Steam version of P4U2 is 64-bit)
rem        build.bat x86    Builds a 32-bit one (not needed for the Steam version)
rem Needs Visual Studio 2022 or its Build Tools, with "Desktop development with C++"
cd /d "%~dp0"
set ARCH=x64
if /i "%~1"=="x86" set ARCH=Win32

set CMAKE=cmake
where cmake >nul 2>nul
if errorlevel 1 (
  set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
  if not exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
    echo Visual Studio was not found. See "Build it yourself" in README.md.
    pause
    exit /b 1
  )
  for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set "VSPATH=%%i"
)
if defined VSPATH set "CMAKE=%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if defined VSPATH if not exist "%CMAKE%" (
  echo CMake was not found. Add "C++ CMake tools for Windows" in the Visual Studio Installer.
  pause
  exit /b 1
)

"%CMAKE%" -S . -B build-%ARCH% -A %ARCH% || goto :fail
"%CMAKE%" --build build-%ARCH% --config Release || goto :fail
build-%ARCH%\Release\test_core.exe || goto :fail
echo.
echo Done: build-%ARCH%\Release\d3d9.dll
echo To make the release zips, run tools\package.ps1
pause
exit /b 0

:fail
echo.
echo The build or the tests failed. See the messages above.
pause
exit /b 1
