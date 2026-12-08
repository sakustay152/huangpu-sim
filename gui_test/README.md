# SFML 最简图形界面教程

本目录是《黄埔江上又一人》课程项目的“多做一个最简界面”交付：
保留原控制台的操作方式、分级页面和游戏规则，只额外加一个 SFML 3.1 窗口。

## 先看什么

1. **完全新手**：从 `教程.md` 第 0 节开始，按顺序读。
2. **只想运行**：看 `运行说明.txt`，或直接双击 `build.bat`。
3. **写报告/答辩**：看 `方案设计.md` 的约束、架构、兼容性和 Q&A。
4. **只想确认“有没有改组长的逻辑”**：看 `改动说明-正式版.docx`。
5. **文件位置 / VS 构建 / 推送分支**：看 `../docs/组员E交付说明-图形界面.md`。
6. **看效果**：`截图/` 里有 12 张运行截图。

## 构建与运行

```bat
cd /d D:\cpp_project\protect_s\gui_test
build.bat
cd build
huangpu_gui_min.exe
```

默认启动停在标题页，`seed=20260901`，`data/` 数值不变。
SFML 使用项目内已有的 `..\SFML-3.1.0`，不需要另外下载。

### Visual Studio（已整合进根工程）

```bat
cd ..
build-vs.bat
start build-vs\HuangpuSim.sln
```

根 `CMakeLists.txt` 已新增 `huangpu_gui` 目标，`build-vs\HuangpuSim.sln` 里会同时看到
`huangpu_sim` / `huangpu_simulate` / `huangpu_tests` / `huangpu_gui` 四个项目；
`huangpu_gui` 排在第一位，如未自动选中，右键“设为启动项目”后按 F5 运行。

鼠标点击是**额外入口**，不改变任何操作逻辑：

- 标题、校园、移动、背包、炒股、事件、周报、存读档、结局、帮助均可点击；
- 点 `[1]`、`[q]`、事件选项、存档槽位、炒股按钮，等于输入对应命令；
- 市场页按约定不响应点击，买卖仍用 `b` / `s` 键盘命令；
- 键盘命令完全保留，画面文字和布局没有任何变化。

背景使用 `assets/shu_logo.png` 的 SHU 校徽，居中、半透明水印；替换同名 PNG 即可更换。
构建时 `build.bat` / CMake 会把 `assets/` 拷到 exe 旁边。

## 文件

| 文件 | 说明 |
| --- | --- |
| `main.cpp` | 单文件实现：`GuiScreen` + 11 个页面 + `GuiApp` + `main` |
| `CMakeLists.txt` | 独立 CMake 工程（可选构建方式） |
| `build.bat` | 自包含 MSVC 一键构建（不需要旧 `build/` 产物） |
| `教程.md` | 新手教程：SFML 3 基础、逐块代码讲解、构建、排错 |
| `方案设计.md` | 设计说明：约束、方案比较、架构、流程、测试、答辩 |
| `改动说明-正式版.docx` | 正式 Word：改动范围、逻辑未修改说明、验证方法与自查命令 |
| `assets/shu_logo.png` | SHU 校徽背景素材（透明 PNG）；替换同名文件即可换背景 |
| `运行说明.txt` | 最简操作卡 |
| `截图/` | 标题、事件、校园、市场、炒股、周报、存档、帮助、背包、结局 |

## 设计一句话

> 逻辑不动、页面不动、命令不动；只把 `std::cout` 换成 `window.draw`，把 `std::getline` 换成 SFML 事件；鼠标点击只是把“点中的标记”翻译成原命令。

> 文件说明：`改动说明-正式版.docx` 是当前文档；`改动说明.docx` 是上一版（生成后被预览进程占用，暂未删除），请以正式版为准。
