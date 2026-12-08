# 组员 E 交付说明 —— SFML 图形界面（点击式）

> 对应《模拟经营项目分工.md》第 7.2 节 E（SFML 界面）与第 10 节交付要求。
> 本文是交接文档，也是课程报告“实施方案 / 个人贡献”章节的素材。
> 交付分支：`feature/gui-integration`
> 最新提交：以 `git log -1` 为准（本文提交）；界面整合提交：`105cb3c`
> 远端：`origin`（`git@github.com:sakustay152/huangpu-sim.git`）

---

## 1. 交付范围与分工对照

| 分工要求（E） | 交付物 | 状态 |
| --- | --- | --- |
| 用 SFML 3.1 做图形界面 | `gui_test/main.cpp`（单文件，11 个页面 + `GuiApp`） | ✅ |
| 保留原控制台操作方式 | 仍输入 `1`、`2`、`b 4 20`、`q` 等命令 | ✅ |
| 保留分级页面 | 标题/校园/移动/市场/背包/炒股/事件/周报/存读档/结局/帮助 | ✅ |
| 不修改游戏逻辑 | `src/`、`include/`、`main/`、`tests/`、`data/` 零改动 | ✅ |
| 默认状态 | 启动停标题页，`seed=20260901`，`data/` 数值不变 | ✅ |
| 最简实现 | 文字 + 矩形 + 输入框；无贴图/动画/音频 | ✅ |
| 可回归测试 | 控制台版、模拟器、111 项规则测试保留 | ✅ |
| 鼠标点击（额外要求） | 现有菜单/选项/槽位/炒股按钮可点，等价于原命令 | ✅ |
| Visual Studio 构建 | 根 CMake 的 `huangpu_gui` 目标 + `build-vs.bat` | ✅ |

---

## 2. 文件存放在哪里（先看这里）

### 2.1 工程根目录

```text
D:\cpp_project\protect_s
```

### 2.2 图形界面源码

```text
D:\cpp_project\protect_s\gui_test\main.cpp
```

这是唯一新增的 C++ 源文件，约 1510 行，包含：

- `GuiScreen` 基类；
- 11 个页面类；
- `GuiApp`（窗口、流程、点击处理）；
- `main()`。

### 2.3 构建相关文件

| 文件 | 绝对路径 | 用途 |
| --- | --- | --- |
| 根 CMake | `D:\cpp_project\protect_s\CMakeLists.txt` | 已加入 `huangpu_gui` 目标；生成 4 个 VS 项目 |
| VS 生成脚本 | `D:\cpp_project\protect_s\build-vs.bat` | 一键生成/编译 VS 解决方案 |
| 控制台构建 | `D:\cpp_project\protect_s\build.bat` | 只构建控制台/模拟器/测试 |
| VS 解决方案 | `D:\cpp_project\protect_s\build-vs\HuangpuSim.sln` | **本机生成**，不提交 git |
| VS 图形版 exe | `D:\cpp_project\protect_s\build-vs\Release\huangpu_gui.exe` | Visual Studio 构建产物 |
| VS 控制台版 exe | `D:\cpp_project\protect_s\build-vs\Release\huangpu_sim.exe` | VS 构建产物 |
| VS 模拟器 exe | `D:\cpp_project\protect_s\build-vs\Release\huangpu_simulate.exe` | VS 构建产物 |
| VS 测试 exe | `D:\cpp_project\protect_s\build-vs\Release\huangpu_tests.exe` | VS 构建产物 |
| 单目录构建脚本 | `D:\cpp_project\protect_s\gui_test\build.bat` | 不走 VS 时的备用构建 |
| 单目录 exe | `D:\cpp_project\protect_s\gui_test\build\huangpu_gui_min.exe` | 备用构建产物 |

> `build-vs/` 是 CMake 生成物，已加入 `.gitignore`，**不会推送**。
> 换一台机器后，在根目录运行 `build-vs.bat` 重新生成即可。

### 2.4 文档与截图

| 内容 | 绝对路径 |
| --- | --- |
| 新手教程 | `D:\cpp_project\protect_s\gui_test\教程.md` |
| 方案设计 | `D:\cpp_project\protect_s\gui_test\方案设计.md` |
| 正式 Word（改动说明） | `D:\cpp_project\protect_s\gui_test\改动说明-正式版.docx` |
| 操作卡 | `D:\cpp_project\protect_s\gui_test\运行说明.txt` |
| SHU 校徽背景素材 | `D:\cpp_project\protect_s\gui_test\assets\shu_logo.png` |
| 12 张运行截图 | `D:\cpp_project\protect_s\gui_test\截图\` |
| 本文 | `D:\cpp_project\protect_s\docs\组员E交付说明-图形界面.md` |

### 2.5 原工程文件（未改动）

```text
D:\cpp_project\protect_s\include\
D:\cpp_project\protect_s\src\
D:\cpp_project\protect_s\main\
D:\cpp_project\protect_s\tests\
D:\cpp_project\protect_s\data\
```

这些是组长的规则层/数据层，**本次没有修改**。

### 2.6 旧文件/归档

| 路径 | 状态 |
| --- | --- |
| `D:\cpp_project\protect_s\gui\` | 已删除（旧的一屏仪表盘样例） |
| `D:\cpp_project\protect_s\dist\gui-demo-win64\` | 保留作历史参考 |
| `D:\cpp_project\protect_s\docs\SFML图形界面教程.md` | 旧教程，顶部已加归档说明 |
| `D:\cpp_project\protect_s\docs\源码汇编.md` | 工作区原有未提交修改，本次未动 |

### 2.7 一页纸文件树

```text
D:\cpp_project\protect_s\
├─ CMakeLists.txt              ← 已加入 huangpu_gui 目标
├─ build.bat                   ← 控制台/模拟器/测试
├─ build-vs.bat                ← 生成 VS 解决方案
├─ README.md                   ← 构建/运行说明
├─ build-vs\                   ← 本机生成，git 忽略
│  ├─ HuangpuSim.sln
│  └─ Release\
│     ├─ huangpu_gui.exe
│     ├─ huangpu_sim.exe
│     ├─ huangpu_simulate.exe
│     └─ huangpu_tests.exe
├─ gui_test\                   ← 本次交付
│  ├─ main.cpp
│  ├─ build.bat
│  ├─ CMakeLists.txt
│  ├─ README.md
│  ├─ 教程.md
│  ├─ 方案设计.md
│  ├─ 改动说明-正式版.docx
│  ├─ 运行说明.txt
│  ├─ assets\
│  │  ├─ shu_logo.png         ← SHU 校徽背景（透明 PNG）
│  │  └─ README.txt           ← 素材来源说明
│  ├─ 截图\
│  └─ build\                   ← 单目录构建产物（git 忽略）
├─ docs\
│  ├─ 组员E交付说明-图形界面.md ← 本文
│  ├─ 组长交付说明.md
│  └─ ...
├─ include\  src\  main\  tests\  data\   ← 原工程，未改
└─ dist\  SFML-3.1.0\  .vs\   ← 历史/依赖/IDE，git 忽略 SFML 与 .vs
```

---

## 3. 我改了/新增了哪些文件

| 类别 | 路径 | 说明 |
| --- | --- | --- |
| 新增 | `gui_test/main.cpp` | SFML 图形化控制台 + 点击 |
| 新增 | `gui_test/build.bat` / `gui_test/CMakeLists.txt` | 单目录备用构建 |
| 新增 | `gui_test/教程.md` / `方案设计.md` / `运行说明.txt` / `改动说明-正式版.docx` / `截图/` | 交付文档 |
| 新增 | `build-vs.bat` | VS 解决方案生成脚本 |
| 修改 | `CMakeLists.txt` | 新增 `huangpu_gui` 目标 |
| 修改 | `README.md` | VS 构建与 GUI 说明 |
| 修改 | `build.bat` | 保留控制台/模拟器/测试；GUI 交给 VS |
| 修改 | `.gitignore` | 忽略 `build-vs/`、`SFML-3.1.0/`、`.vs/`、旧 Word |
| 修改 | `docs/SFML图形界面教程.md` | 顶部加归档说明 |
| 删除 | `gui/CMakeLists.txt` / `gui/README.md` / `gui/main_gui.cpp` | 旧样例 |

**未修改**：`src/`、`include/`、`main/`、`tests/`、`data/`。

---

## 4. 用 Visual Studio 打开、构建、运行

### 4.1 生成解决方案

在项目根目录：

```bat
cd /d D:\cpp_project\protect_s
build-vs.bat
```

或手动：

```bat
cmake -S . -B build-vs -G "Visual Studio 17 2022" -A x64
cmake --build build-vs --config Release
```

### 4.2 打开

```bat
start D:\cpp_project\protect_s\build-vs\HuangpuSim.sln
```

或在 Visual Studio 里：

```text
文件 → 打开 → 项目/解决方案 → build-vs\HuangpuSim.sln
```

### 4.3 运行

解决方案里有 4 个项目：

```text
huangpu_gui
huangpu_sim
huangpu_simulate
huangpu_tests
```

`huangpu_gui` 排在第一位；如未自动选中，右键 → **设为启动项目**，按 **F5**。

图形版 exe：

```text
D:\cpp_project\protect_s\build-vs\Release\huangpu_gui.exe
```

---

## 5. 在 Visual Studio 里推送分支

### 5.1 确认分支

Visual Studio 右下角状态栏应显示：

```text
feature/gui-integration
```

### 5.2 打开 Git Changes

```text
视图 → Git 更改
```

或：

```text
Git → Git 更改
```

### 5.3 不要提交 `docs/源码汇编.md`

Git Changes 里可能还会显示：

```text
docs/源码汇编.md
```

这是工作区原本就有的修改，**不要暂存/提交**。  
右键 → **取消暂存（Unstage）**，保持未暂存即可。

### 5.4 推送

本次 GUI 的 29 个文件在提交 `105cb3c` 里；本文随分支最新提交。直接：

```text
Git → 推送（Push）
```

或点 Git Changes 上方的 **Push** 箭头。

第一次推送新分支时，Visual Studio 可能显示 **发布分支（Publish Branch）**：

- 远程：`origin`
- 分支：`feature/gui-integration`

点击 **发布/推送**。

### 5.5 命令行方式（备用）

```bat
cd /d D:\cpp_project\protect_s
git push -u origin feature/gui-integration
```

推送后检查：

```text
https://github.com/sakustay152/huangpu-sim/tree/feature/gui-integration
```

> 远端是 SSH 地址；如果 VS 提示认证失败，先执行 `ssh -T git@github.com` 检查 SSH key，
> 或改用 HTTPS：`git remote set-url origin https://github.com/sakustay152/huangpu-sim.git`。

---

## 6. 页面与操作

| 页面 | 键盘 | 鼠标点击 |
| --- | --- | --- |
| 标题 | `1/2/3/0` | 点 `[1]`~`[0]` |
| 校园 | `1-9`、`x`、`h`、`q` | 点菜单项 |
| 移动 | `1-6`、`q` | 点地点行、`[q]` |
| 市场 | `b/s` + 序号 + 数量 | **不响应**（按约定） |
| 背包 | 任意键返回 | 任意点击返回 |
| 炒股 | `1-6`、`b/s/l/learn/q` | 点 `[1:...]` 等按钮 |
| 事件 | 选项编号、回车 | 点选项；结果页任意点击 |
| 周报 | 回车 | 任意点击 |
| 存读档 | `0-3`、`q` | 点槽位、`[q]` |
| 结局 | 回车 | 任意点击 |
| 帮助 | 任意键 | 任意点击 |

点击只做“标记 → 原命令”的翻译，调用同一个 `handleInput`，不新增规则。

---

## 7. 与组长框架的对接

| 功能 | 复用的原接口 |
| --- | --- |
| 页面栈 | `IScreen`、`ScreenManager` |
| 上下文 | `GameContext` |
| 行动 | `Session::runAction` |
| 周结算 | `WeekSettlement::run` |
| 交易 | `TradeSystem` |
| 炒股 | `StockSystem` |
| 结局 | `EndingJudge::judge` |
| 存读档 | `SaveManager` + `GameContext::toJson/loadFromJson` |

`GuiApp` 里只有“新局/行动/结算/弹窗/结局”的流程调度，规则计算全部调用原系统。
原 `Game.cpp`、`Screens.cpp` 以及所有规则类未修改。

---

## 8. 验证记录

| 检查项 | 方法 | 结果 |
| --- | --- | --- |
| 逻辑文件 | `git diff --stat -- src include main tests data` | 无输出，0 文件 |
| VS 构建 | `build-vs.bat` / CMake Release | 4 个目标全部成功 |
| 规则测试 | `build-vs\Release\huangpu_tests.exe` | 111/111 通过 |
| 图形版启动 | `build-vs\Release\huangpu_gui.exe` | 默认标题页 |
| 点击测试 | 标题→事件→选项→校园→移动→背包→返回→炒股买入 | 通过 |
| 市场点击 | 点击市场行 | 无响应（符合约定） |
| 画面一致性 | 标题/事件/校园截图 SHA-256 | 与改动前一致 |

---

## 9. 已知边界 / 后续

1. 市场页按约定不加鼠标买卖，仍用 `b/s`；
2. 窗口固定 1280×720，不做缩放/全屏；
3. `GuiApp` 有一小段流程调度副本；若原 `Game` 流程调整，需要同步检查；
4. `build-vs/` 不提交，换机器运行 `build-vs.bat`；
5. `docs/源码汇编.md` 的未提交修改是工作区原有的，不要混入本次提交。

---

## 10. 常用命令速查

```bat
:: 生成 VS 解决方案 + 构建
cd /d D:\cpp_project\protect_s
build-vs.bat

:: 打开解决方案
start build-vs\HuangpuSim.sln

:: 运行 GUI
build-vs\Release\huangpu_gui.exe

:: 运行规则测试
build-vs\Release\huangpu_tests.exe

:: 推送分支（命令行）
git push -u origin feature/gui-integration
```

---

## 11. 一句话总结

> 源码在 `gui_test/main.cpp`；VS 解决方案在 `build-vs/HuangpuSim.sln`（本机生成、不提交）；  
> 规则层零改动；分支 `feature/gui-integration`，界面整合提交 `105cb3c`，本文随分支最新提交。
