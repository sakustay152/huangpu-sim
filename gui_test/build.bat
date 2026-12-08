@echo off
REM ============================================================
REM Minimal SFML GUI - self-contained one-click build (MSVC)
REM It compiles ../src into build\obj, so it does NOT depend on
REM the root build\huangpu_core.lib (which may be old/locked).
REM Output: build\huangpu_gui_min.exe (with data\ and SFML DLLs)
REM ============================================================
setlocal
for %%I in ("%~dp0..") do set "GAME_DIR=%%~fI"
cd /d "%~dp0"

set "VSDIR=D:\vision studio"
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=D:\VisualStudio\Community_2026"
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" (
    echo [ERROR] MSVC not found. Edit VSDIR in build.bat.
    exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo [ERROR] vcvars64.bat failed.
    exit /b 1
)

set "SFML_ROOT=%GAME_DIR%\SFML-3.1.0"
if not exist "%SFML_ROOT%\lib\sfml-graphics.lib" (
    echo [ERROR] SFML not found: %SFML_ROOT%
    echo         Make sure SFML-3.1.0 is inside protect_s\.
    exit /b 1
)

if not exist build mkdir build
if not exist build\obj mkdir build\obj
del /q build\obj\*.obj 2>nul

echo [1/4] Collecting ../src sources ...
set "RSP=build\sources.rsp"
type nul > "%RSP%"
for /r "%GAME_DIR%\src" %%f in (*.cpp) do @echo "%%f">>"%RSP%"

echo [2/4] Compiling game logic (../src -^> build\huangpu_core_min.lib) ...
cl /nologo /std:c++17 /utf-8 /EHsc /W3 /O2 /I"%GAME_DIR%\include" /I"%GAME_DIR%\third_party" /c /Fo:build\obj\ @"%RSP%"
if errorlevel 1 (
    echo [ERROR] Game logic compile failed.
    exit /b 1
)
lib /nologo /out:build\huangpu_core_min.lib build\obj\*.obj
if errorlevel 1 (
    echo [ERROR] Library step failed.
    exit /b 1
)

echo [3/4] Compiling minimal GUI (main.cpp) ...
cl /nologo /std:c++17 /utf-8 /EHsc /W3 /O2 /I"%GAME_DIR%\include" /I"%GAME_DIR%\third_party" /I"%SFML_ROOT%\include" main.cpp build\huangpu_core_min.lib /Fe:build\huangpu_gui_min.exe /link /LIBPATH:"%SFML_ROOT%\lib" sfml-graphics.lib sfml-window.lib sfml-system.lib
if errorlevel 1 (
    echo [ERROR] GUI compile failed.
    exit /b 1
)
del /q main.obj 2>nul

echo [4/4] Copying data\, assets\ and SFML DLLs ...
xcopy /E /I /Y "%GAME_DIR%\data" build\data >nul
xcopy /E /I /Y assets build\assets >nul
copy /y "%SFML_ROOT%\bin\sfml-graphics-3.dll" build\ >nul
copy /y "%SFML_ROOT%\bin\sfml-window-3.dll" build\ >nul
copy /y "%SFML_ROOT%\bin\sfml-system-3.dll" build\ >nul

echo.
echo Build OK: build\huangpu_gui_min.exe
echo Double-click it, or run it from the build\ folder.
exit /b 0
