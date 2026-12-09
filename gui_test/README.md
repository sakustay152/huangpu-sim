# SFML 图形界面

组员 E 的 SFML 界面在独立的 Windows 窗口里用文字呈现校园、市场、股市和事件。根工程的正式运行版为 `huangpu_gui.exe`。两套界面都调用 `huangpu_core` 中的规则对象，共用配置和校徽素材，各自管理界面和存档目录。

## 构建与运行

安装 CMake 3.21+、Visual Studio C++ 工具和 Windows x64 的 SFML 3.1 开发包。在仓库根目录运行：

```bat
build-vs.bat -DHUANGPU_BUILD_SFML_GUI=ON -DSFML_DIR="D:/SFML-3.1.0/lib/cmake/SFML"
cd build-vs\sfml\Release
huangpu_gui_sfml.exe
```

本目录的 `build.bat -DSFML_DIR=...` 也会调用根构建脚本。以 exe 所在目录为工作目录启动。程序读取 `data/`，默认把进度写入 `sfml-saves/`。使用 `--frames 10` 可运行十帧并生成标题页截图。

## 操作和源码

- 可等比缩放窗口。点击页面中的编号，也可输入编号后按回车。市场支持 `b <编号> [数量|max]` 和 `s <编号> [数量|max]`。
- 股市支持固定金额买入、最大买入、清仓、杠杆切换、自定义金额和学习。输入 `b 100`、`b all` 或快捷买入编号时，试算随输入变化。试算调用 `StockSystem::quoteBuy`，买入调用 `StockSystem::buy`。
- `GuiScreen` 实现 `IScreen`，校园、股市、事件等具体页面各自实现 `handleInput`。普通行动由 `Session` 执行，跨周时再结算。
- `教程.md`、`方案设计.md` 和 `截图/` 是组员原始交付记录。当前构建命令和文件路径以上面的说明为准。

校园页输入 a 打开成就图鉴。可以翻页，也可输入成就暗码并回车。解锁状态会随存档保留。
