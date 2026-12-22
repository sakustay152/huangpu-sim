@echo off
setlocal
cd /d "%~dp0"
REM Use the active developer prompt or locate Visual Studio automatically.
where cl.exe >nul 2>&1 && goto ready
set "FINDER=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%FINDER%" goto missing
for /f "usebackq delims=" %%V in (`"%FINDER%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%V"
if not defined VSROOT goto missing
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 goto fail

:ready
if not exist build\obj mkdir build\obj
set "FLAGS=/nologo /std:c++17 /utf-8 /EHsc /W3 /O2 /Iinclude /Ithird_party /Fobuild\obj\"
REM Use relative paths so a Chinese project folder also works.
(for /d %%D in (src\*) do for %%F in ("%%D\*.cpp") do echo "%%~F") >build\sources.rsp
(for /d %%D in (src\*) do for %%F in ("%%D\*.cpp") do echo "build\obj\%%~nF.obj") >build\objects.rsp
echo [1/3] Compiling the shared game rules ...
cl %FLAGS% /c @build\sources.rsp
if errorlevel 1 goto fail
lib /nologo /out:build\huangpu_core.lib @build\objects.rsp
if errorlevel 1 goto fail

echo [2/3] Linking game, simulator, lessons and tests ...
call :link simulate main\main_simulate.cpp || goto fail
call :link learn tests\learn_by_role.cpp || goto fail
call :link tests tests\test_main.cpp || goto fail
call :link economy_tests tests\economy_tests.cpp || goto fail
call :link social_tests tests\social_tests.cpp || goto fail
call :link gui main\main_gui.cpp main\GuiAudio.cpp || goto fail

echo [3/3] Copying runtime data ...
xcopy /E /I /Y data build\data >nul
if errorlevel 1 goto fail
echo Build OK. Start learn.bat for lessons or build\huangpu_gui.exe for the game.
exit /b 0

:link
cl %FLAGS% %2 %3 build\huangpu_core.lib /Fe:build\huangpu_%1.exe
exit /b %errorlevel%

:missing
echo Install Visual Studio with Desktop development with C++, then try again.
exit /b 1

:fail
echo [ERROR] Build failed. See the first error above.
exit /b 1
