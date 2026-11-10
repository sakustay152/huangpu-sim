# `gui/` —— SFML 3.1 图形界面（组员 E）

本目录是《黄埔江上又一人》的图形界面实现，**只替换界面层**，游戏逻辑（`core/ player/ economy/ events/ stock/ save/`）一行未改。

## 文件

| 文件 | 说明 |
| --- | --- |
| `main_gui.cpp` | 完整的 GUI 样例：HUD、地点、市场、K 线、事件弹窗、周报、结局、存读档 |
| `CMakeLists.txt` | 把 `../src` 编成 `huangpu_core`，链接 `SFML::Graphics`，并把 `data/` 与 SFML DLL 拷到 exe 旁边 |

配套文档（在 `../docs/`）：

- `代码导读-给C++新手.md` —— 游戏代码的逐文件导读
- `SFML图形界面教程.md` —— 从零做 GUI 的完整教程（本目录代码就是它的成品）

## 构建

前置：Windows + Visual Studio 2022（MSVC）、[SFML 3.1.0 Windows/Visual C++ 包](https://www.sfml-dev.org/download/sfml/3.1.0/)。

```bat
:: 1) 进入 MSVC 环境（或在 "x64 Native Tools Command Prompt" 里执行）
call "D:\vision studio\VC\Auxiliary\Build\vcvars64.bat"

:: 2) 配置（SFML_ROOT 改成你自己的 SFML 解压目录）
cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release ^
      -DSFML_ROOT="D:/cpp_project/SFML-3.1.0"

:: 3) 构建
cmake --build build

:: 4) 运行（build/ 里已有 data/ 和 DLL）
build\huangpu_gui.exe
```

> **更省事的做法**：仓库根目录的 `CMakeLists.txt` 已经内置了 `huangpu_gui` 目标，直接
> `cmake -S . -B build -A x64 && cmake --build build --config Release`（在 `protect_s/` 下执行）就会同时生成图形版和控制台版，并且图形版是 Visual Studio 的默认启动项。
> 根目录构建时输出在 `build/Release/huangpu_gui.exe`（NMake 生成器则在 `build/huangpu_gui.exe`）。

> 也可以用 Visual Studio 生成器：`cmake -S . -B build -A x64`，然后 `cmake --build build --config Release`。

## 操作

- 左栏：点击地点移动（耗 1 行动点）
- 中栏：买 / 卖（不耗行动点）
- 右栏：买入 500 / 清仓 / 学股经 / 切杠杆
- 底部：结束本周 / 新游戏；`F5` 存档、`F9` 读档
- 行动点耗尽会自动周结算并弹周报；第 18 周结束进入结局页

命令行参数：

```bat
huangpu_gui.exe --data <数据目录>     :: 默认 data/，找不到会试 ../data、../../data
huangpu_gui.exe --frames 60           :: 跑 60 帧后自动退出并截图（冒烟测试用）
```

## 已打包的可执行版本

不想自己编译的话，`../dist/gui-demo-win64/` 里有一份 Release 构建（含 SFML DLL 与 `data/`），双击 `huangpu_gui.exe` 即可运行，详见该目录的 `运行说明.txt`。

## 说明

- 中文字体使用系统自带的 `C:/Windows/Fonts/simhei.ttf`（备选 `msyh.ttc`、`Deng.ttf`），不随仓库分发字体文件。
- 界面只读 `GoalTracker::snapshot()`、只调 `Session/TradeSystem/StockSystem/WeekSettlement/EndingJudge` 的公开接口，**不自己算总资产、不自己判结局**（约定见 `../docs/C-给E的数据契约.md`）。
- 控制台版（`main/main_console.cpp`）保留作为回归测试；两者共用同一套规则代码。
