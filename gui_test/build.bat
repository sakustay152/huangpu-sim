@echo off
setlocal
call "%~dp0..\build-vs.bat" -DHUANGPU_BUILD_SFML_GUI=ON %*
exit /b %errorlevel%
