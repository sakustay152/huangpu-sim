@echo off
setlocal
cd /d "%~dp0"
chcp 65001 >nul
set "EXE=huangpu_learn.exe"
if exist "%EXE%" goto start
set "EXE=build\huangpu_learn.exe"
if exist "%EXE%" goto start
if exist "build-vs\Release\huangpu_learn.exe" (
    set "EXE=build-vs\Release\huangpu_learn.exe"
    goto start
)
if not exist "build.bat" goto missing
echo 首次运行需要编译，请稍候。
call build.bat
if errorlevel 1 goto missing

:start
if "%~1"=="" goto menu
"%EXE%" "%~1"
exit /b %errorlevel%

:menu
echo.
echo  校园浮生录    五人分工练习
echo  A 林   喝咖啡和买书，哪一步推进时钟？
echo  B 铁   库存有 24 本，今天能买几本？
echo  C 玺   超额下单后，钱包和背包变了吗？
echo  D 昀   拒绝帮忙，会再次收到同一邀请吗？
echo  E 天   选中送礼时，咖啡券用掉了吗？
echo  X 全部     Q 退出
choice /C ABCDEXQ /N /M "请选择一个字母 "
if errorlevel 7 exit /b 0
set "KEY=%errorlevel%"
for /f "tokens=%KEY%" %%R in ("A B C D E all") do set "ROLE=%%R"
"%EXE%" "%ROLE%"
goto menu

:missing
echo 未找到练习程序。可直接使用答辩演示版中的 learn.bat，或先安装 Visual Studio 的 C++ 桌面开发工具。
pause
exit /b 1
