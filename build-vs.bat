@echo off
setlocal
cd /d "%~dp0"
where cmake >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Add Visual Studio CMake or Kitware CMake to PATH.
    exit /b 1
)
cmake -S . -B build-vs -A x64 %*
if errorlevel 1 exit /b 1
cmake --build build-vs --config Release --parallel 4
if errorlevel 1 exit /b 1
echo GUI: %CD%\build-vs\Release\huangpu_gui.exe
if exist "build-vs\sfml\Release\huangpu_gui_sfml.exe" echo SFML: %CD%\build-vs\sfml\Release\huangpu_gui_sfml.exe
