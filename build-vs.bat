@echo off
REM ============================================================
REM Generate + build the Visual Studio 2022 solution
REM Output: build-vs\HuangpuSim.sln (not committed to git)
REM Targets: huangpu_sim / huangpu_simulate / huangpu_tests / huangpu_gui
REM ============================================================
setlocal
cd /d "%~dp0"

set "CMAKE=D:\vision studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%CMAKE%" set "CMAKE=cmake"

"%CMAKE%" -S . -B build-vs -G "Visual Studio 17 2022" -A x64
if errorlevel 1 (
    echo [ERROR] CMake configure failed.
    exit /b 1
)

"%CMAKE%" --build build-vs --config Release
if errorlevel 1 (
    echo [ERROR] Build failed.
    exit /b 1
)

echo.
echo VS solution: %CD%\build-vs\HuangpuSim.sln
echo GUI:         %CD%\build-vs\Release\huangpu_gui.exe
exit /b 0
