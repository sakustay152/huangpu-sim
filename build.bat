@echo off
REM ============================================================
REM One-click build (MSVC direct, no CMake needed)
REM Output in build\: huangpu_gui.exe (SFML GUI)
REM                    huangpu_sim.exe / huangpu_simulate.exe / huangpu_tests.exe
REM SFML is optional: if SFML-3.1.0 is missing, the GUI target is skipped.
REM ============================================================
setlocal
set "VSDIR=D:\vision studio"
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=D:\VisualStudio\Community_2026"
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" (
    echo [ERROR] MSVC toolchain not found, edit VSDIR in this script.
    exit /b 1
)

call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo [ERROR] vcvars64 init failed
    exit /b 1
)

if not exist build mkdir build
del /q build\*.obj build\*.exe build\*.lib 2>nul

REM ---- SFML location (edit if yours differs) ----
set "SFML_ROOT=D:\cpp_project\SFML-3.1.0"

REM ---- response file: src\*.cpp ----
set "RSP=build\sources.rsp"
type nul > %RSP%
for /r src %%f in (*.cpp) do @echo "%%f">>%RSP%

echo [1/4] Compiling rule layer (src/ -^> static lib) ...
cl /nologo /std:c++17 /utf-8 /EHsc /W3 /O2 /Iinclude /Ithird_party /c @%RSP%
if errorlevel 1 goto :fail
move /y *.obj build\ >nul
lib /nologo /out:build\huangpu_core.lib build\*.obj
if errorlevel 1 goto :fail

echo [2/4] Linking console game and simulator ...
cl /nologo /std:c++17 /utf-8 /EHsc /W3 /O2 /Iinclude /Ithird_party main\main_console.cpp build\huangpu_core.lib /Fe:build\huangpu_sim.exe
if errorlevel 1 goto :fail
del /q main_console.obj 2>nul
cl /nologo /std:c++17 /utf-8 /EHsc /W3 /O2 /Iinclude /Ithird_party main\main_simulate.cpp build\huangpu_core.lib /Fe:build\huangpu_simulate.exe
if errorlevel 1 goto :fail
del /q main_simulate.obj 2>nul

echo [3/4] Building tests ...
cl /nologo /std:c++17 /utf-8 /EHsc /W3 /O2 /Iinclude /Ithird_party tests\test_main.cpp build\huangpu_core.lib /Fe:build\huangpu_tests.exe
if errorlevel 1 goto :fail
del /q test_main.obj 2>nul

echo [4/4] Building SFML GUI ...
if not exist "%SFML_ROOT%\lib\sfml-graphics.lib" (
    echo   [WARN] SFML not found at %SFML_ROOT%, skip huangpu_gui.exe
    goto :done
)
cl /nologo /std:c++17 /utf-8 /EHsc /W3 /O2 /Iinclude /Ithird_party /I"%SFML_ROOT%\include" gui\main_gui.cpp build\huangpu_core.lib /Fe:build\huangpu_gui.exe /link /LIBPATH:"%SFML_ROOT%\lib" sfml-graphics.lib sfml-window.lib sfml-system.lib
if errorlevel 1 goto :fail
del /q main_gui.obj 2>nul
copy /y "%SFML_ROOT%\bin\sfml-graphics-3.dll" build\ >nul
copy /y "%SFML_ROOT%\bin\sfml-window-3.dll" build\ >nul
copy /y "%SFML_ROOT%\bin\sfml-system-3.dll" build\ >nul
xcopy /E /I /Y data build\data >nul

:done
echo.
echo Build OK. Run:
echo   cd build  then  huangpu_gui.exe        (SFML GUI, the game)
echo   cd build  then  huangpu_sim.exe        (console demo, regression)
echo   cd build  then  huangpu_simulate.exe   (headless simulator)
echo   cd build  then  huangpu_tests.exe      (rule tests)
exit /b 0

:fail
echo [ERROR] Build failed
exit /b 1
