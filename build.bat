@echo off
rem Builds bin\window-pilot.exe. Needs Visual Studio 2022 or later (or its Build Tools) with the C++ workload.
rem Inside an x64 developer prompt the compiler of that prompt is used.
setlocal
cd /d "%~dp0"
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" goto build

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto missing
set "VSPATH="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH goto missing
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

:build
cmake --preset release || exit /b 1
cmake --build --preset release || exit /b 1
exit /b 0

:missing
echo Visual Studio with the C++ workload was not found.
exit /b 1
