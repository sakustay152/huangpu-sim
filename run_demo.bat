@echo off
setlocal
cd /d "%~dp0"
if exist "build\huangpu_gui.exe" goto direct
if exist "build-vs\Release\huangpu_gui.exe" goto cmake
call build.bat
if errorlevel 1 exit /b 1
:direct
start "" "build\huangpu_gui.exe"
exit /b 0
:cmake
start "" "build-vs\Release\huangpu_gui.exe"
