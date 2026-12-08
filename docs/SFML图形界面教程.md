# SFML 3.1 图形界面教程 —— 给《黄埔江上又一人》做 GUI

> **归档说明**：本文对应旧的 `gui/main_gui.cpp`（一屏仪表盘样例），该目录已按课程要求删除。
> 当前交付的“图形化控制台”实现、构建方法和新手教程见：
> `gui_test/教程.md` 与 `gui_test/方案设计.md`。

> 读者：负责组员 E（SFML UI）的你，C++ 语法大致过关，但没写过图形界面。
> 目标：从"最小窗口"一路做到"能玩完整一学期"的图形版，并且**一行逻辑代码都不用改**。
>
> 本教程里的 API 全部按 **SFML 3.1.0** 写（和你 `D:\cpp_project\SFML-3.1.0` 一致）。SFML 2.x 和 3.x 的接口差别不小，网上老教程很多是 2.x 的，照抄会编译不过 —— 文末有一张"2.x → 3.x 对照表"。
>
> 配套可运行样例：`gui/`（`main_gui.cpp` + `CMakeLists.txt`），已在 Windows + MSVC 19.44 + SFML 3.1.0 上**编译、运行、截图验证通过**；已打包的可执行版在 `dist/gui-demo-win64/`。下面这张图就是它跑起来的样子（截图取自 `assets/gui_demo.png`）：

![GUI 样例截图](assets/gui_demo.png)

---

## 目录

1. 先想清楚：GUI 和游戏逻辑的边界
2. 环境准备（SFML、编译器、字体、DLL）
3. 第一步：最小窗口（能编译、能跑、能关）
4. 第二步：把游戏内核接进来
5. 第三步：画 HUD（只读快照 GoalTracker）
6. 第四步：按钮系统（图标的"点击"怎么变成函数调用）
7. 第五步：行动、行动点、自动周结算
8. 第六步：弹窗（事件选项 / 周报）
9. 第七步：行情表与 K 线图
10. 第八步：存档、结局、重开
11. 第九步：工程化（场景管理、资源、动画、音效、自适应）
12. 完整样例怎么编译运行 + 代码结构
13. 排错手册
14. 两周开发排期与验收清单

---

## 1. 先想清楚：GUI 和游戏逻辑的边界

### 1.1 这个项目的分层

```text
┌────────────────────── 你的工作（组员 E）──────────────────────┐
│  main_gui.cpp：窗口、事件循环、场景切换、按钮、动画、音效        │
│  gui/ 目录：HudScene / MarketScene / StockScene / DialogScene…   │
└───────────────────────────┬───────────────────────────────────┘
                            │  只调用公开方法 + 读只读快照
┌───────────────────────────▼───────────────────────────────────┐
│  逻辑层（组员 A/B/C/D，已冻结）：                                │
│  core/ GameContext Session WeekSettlement EventBus               │
│  player/ wallet inventory trade study energy goal                │
│  economy/ market · events/ 事件与结局 · stock/ 炒股 · save/ 存档  │
└────────────────────────────────────────────────────────────────┘
```

**你可以调用**（都是公开的）：

| 想做什么 | 调用 |
| --- | --- |
| 看玩家全部数值 | `GoalTracker{}.snapshot(ctx)` → `GoalSnapshot` |
| 移动/打工/学习/社交/休息/学股经 | `Session::runAction(ctx, MoveCommand{...})` 等 |
| 买卖商品 | `ctx.trade->buy(ctx, goodsId, qty)` / `sell` |
| 看行情 | `ctx.market->listAt(loc)` / `buyPrice` / `sellPrice` / `trendArrow` |
| 炒股 | `ctx.stock->buy(ctx, yuan)` / `sellAll` / `setLeverage` / `bars()` |
| 结束本周 | `WeekSettlement{ctx}.run()` 拿到 `Report` |
| 新一周固定事件 | `ctx.events->fixedForWeek(week, ctx)` |
| 事件选项 | `Session::applyChoice(ctx, ev, idx)` |
| 判结局 | `EndingJudge::judge(ctx)` |
| 存/读档 | `SaveManager` + `ctx.toJson()` / `loadFromJson` |
| 破产判断 | `ctx.flags->has("bankrupt")` |

**你绝对不能做**（`docs/C-给E的数据契约.md` 里写死了）：

1. 自己算"现金 + 库存估值"当总资产 —— 用 `snapshot().totalAssets`，否则和结局判定漂移。
2. 自己用 `totalAssets >= targetMoney` 判结局 —— 结局只由 `EndingJudge::judge()` 决定（阈值在 `endings.json`）。
3. 直接改 `player->wallet().money_` 之类的私有状态 —— 一律走公开方法。
4. 长期持有 `GameContext*` 跨场景保存 —— 只在当前帧/回调里用（`Game` 会重建上下文）。

### 1.2 两种接入策略，选一个

| 策略 | 做法 | 优点 | 缺点 | 建议 |
| --- | --- | --- | --- | --- |
| **A. GUI 自己开一局**（本教程样例） | `main_gui.cpp` 自己 `new GameContext`，照抄 `Game` 里约 40 行流程（行动点耗尽→周结算→结局） | 自由，事件驱动天然适配 | 要复制一小段流程 | ✅ 推荐 |
| B. 复用 `Game` 类 | 用 `Game::performAction/requestEndWeek/saveGame`，把 `Game::run()` 换成 SFML 循环 | 流程零复制 | `Game::run()` 是控制台阻塞循环，`IScreen::handleInput(std::string)` 对 SFML 事件很别扭，需要改 `Game` | 想把 `IScreen` 复用到底时再考虑 |

> 如果你选了 B：`IScreen::render()` 可以映射成"画一帧"，`handleInput(const std::string&)` 可以映射成"GUI 事件翻译成命令字符串"，但你会失去鼠标、动画的细粒度控制 —— 课程演示建议直接选 A，然后**保留控制台版做回归测试**（`docs/组长交付说明.md` 也是这么安排的）。

### 1.3 你需要复刻的那一小段流程（策略 A）

`src/core/Game.cpp` 里真正"和界面无关"的流程只有这些，照抄即可（样例已实现）：

```text
执行一次消耗行动点的行动
  → 若破产 flag 已置位          → 立刻判结局
  → 若行动点 == 0 且学期未结束   → 周结算
周结算
  → WeekSettlement{ctx}.run()
  → 自动存档（可选）
  → 收集固定事件（下周）
  → 若学期结束 → EndingJudge::judge() → 结局页
```

---

## 2. 环境准备

### 2.1 你手里已有的东西

```text
D:\cpp_project\
├── SFML-3.1.0\                 ← 官方 Windows MSVC 预编译包
│   ├── include\SFML\           ← 头文件
│   ├── lib\                    ← .lib（MSVC 专用！）+ cmake\SFML\ 包配置
│   └── bin\                    ← DLL：sfml-graphics-3.dll 等（运行时要跟 exe 放一起）
└── protect_s\                  ← 游戏源码
```

确认三件事：

1. `lib\cmake\SFML\SFMLConfig.cmake` 存在 → 才能 `find_package(SFML 3)`。
2. `lib\sfml-graphics.lib`（release）和 `sfml-graphics-d.lib`（debug）存在 → 是 MSVC 包，MinGW 用不了。
3. `bin\sfml-graphics-3.dll` 存在 → 运行时必须能找到它。

### 2.2 字体（做中文界面必须提前解决）

SFML 只是"画字形"，不提供字体。中文必须加载一个含汉字的字体文件：

| 字体 | 路径 | 说明 |
| --- | --- | --- |
| 黑体 | `C:/Windows/Fonts/simhei.ttf` | ✅ 样例使用，体积小、字形全 |
| 微软雅黑 | `C:/Windows/Fonts/msyh.ttc` | 备选（TTC 集合字体，SFML 通常能加载） |
| 等线 | `C:/Windows/Fonts/Deng.ttf` | 备选 |

**踩坑记录（样例真遇到过）**：`¥`（U+00A5）在 simhei 里没有字形，会画成方块 `□`；换成全角 `￥`（U+FFE5）就正常。所以样例里所有金额都用 `￥`。**你以后加任何符号（▲▼★→）都要先在字体里确认有字形**，否则就是一个个方块。

### 2.3 编译器与运行库

- 用 **MSVC**（Visual Studio 2022，你机器上是 `D:\vision studio`）。
- Debug 构建链接 `sfml-*-d.lib`，Release 链接 `sfml-*.lib` —— `find_package(SFML)` 会自动处理。
- MSVC 必须给**所有**源文件加 `/utf-8`（源码是 UTF-8 无 BOM，中文字面量否则会按 GBK 解析报 `C2001`）。

---

## 3. 第一步：最小窗口

### 3.1 目录结构

```text
my_gui/
├── CMakeLists.txt
└── main.cpp
```

### 3.2 CMakeLists.txt（可直接用）

```cmake
cmake_minimum_required(VERSION 3.20)
project(huangpu_gui LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SFML_ROOT "D:/cpp_project/SFML-3.1.0")   # 改成你的路径
set(SFML_DIR  "${SFML_ROOT}/lib/cmake/SFML")
find_package(SFML 3 COMPONENTS Graphics REQUIRED)

if (MSVC)
    add_compile_options(/utf-8 /W3)
endif()

add_executable(huangpu_gui main.cpp)
target_link_libraries(huangpu_gui PRIVATE SFML::Graphics)

# DLL 版 SFML：把 bin 里的 DLL 拷到 exe 旁边
add_custom_command(TARGET huangpu_gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${SFML_ROOT}/bin" $<TARGET_FILE_DIR:huangpu_gui>)
```

> 为什么只链接 `SFML::Graphics`？SFML 的 CMake 包会传递依赖：`Graphics → Window → System`，不用逐个写。

### 3.3 main.cpp（最小可运行）

```cpp
#include <SFML/Graphics.hpp>
#include <optional>

int main() {
    // SFML 3：VideoMode 用 Vector2u 构造
    sf::RenderWindow window(sf::VideoMode({1280u, 720u}), "Hello SFML 3");
    window.setFramerateLimit(60);

    while (window.isOpen()) {
        // SFML 3：pollEvent 返回 std::optional<sf::Event>
        while (const std::optional<sf::Event> event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>()) window.close();
            if (const auto* key = event->getIf<sf::Event::KeyPressed>())
                if (key->code == sf::Keyboard::Key::Escape) window.close();
        }
        window.clear(sf::Color(24, 26, 32));
        window.display();
    }
}
```

### 3.4 构建与运行

```bat
:: 先让 MSVC 环境生效（在 "x64 Native Tools Command Prompt" 里可跳过）
call "D:\vision studio\VC\Auxiliary\Build\vcvars64.bat"

cmake -S . -B build -G "NMake Makefiles"
cmake --build build
build\huangpu_gui.exe
```

**成功标志**：弹出一个深色空窗口，按 Esc 或点 × 能关。

如果失败，先去第 13 节排错手册对号入座，别在这里卡住。

---

## 4. 第二步：把游戏内核接进来

### 4.1 头文件与链接

你的 GUI 工程需要：

- `include_directories(protect_s/include protect_s/third_party)`
- 把 `protect_s/src/**/*.cpp` 编成静态库（样例的 CMake 就是这么做的），再 `target_link_libraries(huangpu_gui PRIVATE huangpu_core SFML::Graphics)`。

**不要**把 `main/main_console.cpp` 编进来（它有自己的 `main`）。

### 4.2 生命周期：谁拥有 GameContext

```cpp
ConfigManager config(dataDir);   // 启动即校验，数据错会抛异常
Random        rng(seed);
EventBus      bus;
SaveManager   saves(saveDir);

auto ctx = std::make_unique<GameContext>(config, rng, bus);
ctx->initNewGame();              // 加启动资金、第 1 周行情、情报、广播 WeekStarted
```

要点：

- `ConfigManager/Random/EventBus/SaveManager` 必须**活得比 ctx 久**（`GameContext` 里存的是引用）。
- 重开一局：`ctx = std::make_unique<GameContext>(config, rng, bus); ctx->initNewGame();`（旧 ctx 析构会自动退订 EventBus）。
- 数据目录：默认 `data`，从别的目录启动就显式传绝对路径（样例默认 `D:/cpp_project/protect_s/data`）。

### 4.3 中文字体与 UTF-8（必读）

```cpp
sf::Font font;
font.openFromFile("C:/Windows/Fonts/simhei.ttf");   // SFML 3：openFromFile，不是 loadFromFile

// 关键：std::string 里的中文是 UTF-8，sf::String 默认按本地编码(GBK)解释
sf::Text text(font, sf::String::fromUtf8(s.begin(), s.end()), 20);
```

写个工具函数，整个项目都用它：

```cpp
sf::String u8(const std::string& s) { return sf::String::fromUtf8(s.begin(), s.end()); }

sf::Text makeText(const sf::Font& f, const std::string& s, unsigned size,
                  sf::Color c = sf::Color::White) {
    sf::Text t(f, u8(s), size);   // SFML 3：Text 构造时必须给字体
    t.setFillColor(c);
    return t;
}
```

三个坑：

1. **忘了 `fromUtf8`** → 窗口里全是 `????` 或乱码。
2. **忘了 `/utf-8`** → 编译期 `C2001`，或者字符串本身就是坏的。
3. **字体缺字形** → 个别字符变 `□`（见 2.2 的 `￥` 记录）。

### 4.4 先验证"能读到游戏数据"

在开窗之前插一段打印：

```cpp
std::printf("商品数=%zu 地点数=%zu 现金=%d\n",
            config.goods().size(), config.locations().size(),
            ctx->player->wallet().get());
```

能打印出 `商品数=12 地点数=6 现金=3000` 就说明链接和数据都通了。

---

## 5. 第三步：画 HUD（只读快照）

### 5.1 不要自己算总资产

`GoalTracker::snapshot()` 一次给你 16 个字段（`docs/C-给E的数据契约.md` 有完整表）：

```cpp
GoalTracker goals;
GoalSnapshot s = goals.snapshot(*ctx);

// s.week / s.weeks        当前周/总周数（18）
// s.actionsLeft / s.apPerWeek   行动点 6
// s.cash / s.inventoryValue / s.totalAssets   现金/库存估值/总资产
// s.studyScore / s.passScore / s.failed        学业
// s.maxAffinity                                 最高好感
// s.stamina / s.staminaMax                      体力
// s.slotsUsed / s.slotsMax                      背包格
```

画法（样例的实现，简化版）：

```cpp
void drawHud(const GoalSnapshot& s) {
    // 背景条
    sf::RectangleShape bar({1248.f, 64.f});
    bar.setPosition({16.f, 12.f});
    bar.setFillColor(sf::Color(38, 42, 52));
    window.draw(bar);

    std::string line = "第 " + std::to_string(s.week) + "/" + std::to_string(s.weeks) +
                       " 周   行动点 " + std::to_string(s.actionsLeft) + "/" +
                       std::to_string(s.apPerWeek) + "   现金 ￥" + std::to_string(s.cash) +
                       "   总资产 ￥" + std::to_string(s.totalAssets) + ...
    auto t = makeText(font, line, 19, sf::Color(235, 238, 245));
    t.setPosition({30.f, 32.f});
    window.draw(t);
}
```

### 5.2 进度条（总资产 / 学业 / 体力）

```cpp
void drawBar(float x, float y, float w, float h, float ratio, sf::Color color) {
    ratio = std::clamp(ratio, 0.f, 1.f);
    sf::RectangleShape bg({w, h});   bg.setPosition({x, y});
    bg.setFillColor(sf::Color(50, 55, 66));
    sf::RectangleShape fg({w * ratio, h}); fg.setPosition({x, y});
    fg.setFillColor(color);
    window.draw(bg); window.draw(fg);
}
// 例：总资产进度 = s.totalAssets / (float)s.targetMoney
```

> 注意：进度条只是**显示**。别拿它当结局判定。

---

## 6. 第四步：按钮系统

### 6.1 一个最小按钮

```cpp
struct Button {
    sf::FloatRect rect;                 // SFML 3：FloatRect({x,y},{w,h})
    std::string label;
    std::function<void()> onClick;
};
std::vector<Button> buttons;

// 每帧重建（几十个按钮，完全无压力；状态变化后自动是最新的）
buttons.clear();
buttons.push_back({sf::FloatRect({800.f, 145.f}, {46.f, 32.f}), "买",
                   [&] { feedback = ctx->trade->buy(*ctx, "used_book", 1).msg; }});
```

### 6.2 命中检测与悬停

```cpp
// 事件里：鼠标按下
if (const auto* mb = event->getIf<sf::Event::MouseButtonPressed>()) {
    if (mb->button == sf::Mouse::Button::Left) {
        sf::Vector2f p(static_cast<float>(mb->position.x), static_cast<float>(mb->position.y));
        for (const auto& b : buttons)         // 拷贝一份再遍历：回调里可能重建界面
            if (b.rect.contains(p)) { b.onClick(); break; }
    }
}

// 绘制里：悬停高亮
sf::Vector2i mp = sf::Mouse::getPosition(window);
bool hover = b.rect.contains({(float)mp.x, (float)mp.y});
```

### 6.3 文字居中（SFML 的小坑）

`setPosition` 设的是**文字左上角**，而 `getLocalBounds()` 的 `position` 可能不是 0（字形留白），所以要减掉：

```cpp
sf::Text t = makeText(font, b.label, 15);
sf::FloatRect tb = t.getLocalBounds();
t.setPosition({b.rect.position.x + (b.rect.size.x - tb.size.x) * 0.5f - tb.position.x,
               b.rect.position.y + (b.rect.size.y - tb.size.y) * 0.5f - tb.position.y});
```

### 6.4 重要：先画按钮再画弹窗

样例踩过的坑：事件弹窗的按钮文字先画、按钮底板后画 → 文字被底板盖住，出现"空按钮"。
规则：**同一个按钮的底板和文字，由同一个函数一次画完**（样例的 `drawButtons(from, to)` 就是这个用途）。

---

## 7. 第五步：行动、行动点、自动周结算

### 7.1 一次行动 = `Session::runAction`

```cpp
void doCommand(std::unique_ptr<ICommand> cmd) {
    ActionOutcome out = Session::runAction(*ctx, *cmd);
    ctx->lastFeedback = out.result.msg;      // 给 UI 显示
    if (out.event) modalEvent = out.event;   // 触发了随机事件 → 下一个界面弹出
    if (out.result.ok && out.result.consumedAp) afterTurn();
}
```

`Session::runAction` 内部做了四件事（`src/core/Session.cpp`）：

1. 行动点不够 → 直接返回失败；
2. `cmd.execute(ctx)`；
3. 成功且消耗行动点 → 行动点 -1、`Market::onDayTick()`、`StockSystem::onTick()`、广播 `ActionTakenEvent`；
4. 按 `eventChance`（0.22）摇一个随机事件，**交给你决定怎么弹**。

### 7.2 行动点耗尽 → 自动结算

```cpp
void afterTurn() {
    if (ctx->flags->has("bankrupt")) { ending = EndingJudge::judge(*ctx); return; }
    if (ctx->time->actionsLeft() == 0 && !ctx->time->isSemesterOver()) endWeek();
}
```

### 7.3 周结算

```cpp
WeekSettlement settle(*ctx);
WeekSettlement::Report rep = settle.run();   // 8 个步骤，顺序固定
// rep.lines 是可直接显示的中文句子；rep.moneyBefore/After 是前后现金
auto evs = ctx->events->fixedForWeek(ctx->time->week(), *ctx);  // 新一周的固定事件
if (ctx->time->isSemesterOver()) ending = EndingJudge::judge(*ctx);
```

`rep.lines` 直接逐行画出来就是周报，不需要你拼文案。

### 7.4 交易（不消耗行动点）

```cpp
TradeResult r = ctx->trade->buy(*ctx, goodsId, qty);
feedback = r.msg;                 // 已含"限购只剩 3 件"这类完整中文提示
if (!r.ok) {
    // r.code 是枚举：WrongLocation / NotEnoughCash / NotEnoughSlot / QuotaExceeded ...
    // 可以按 code 播不同音效 / 把那一行标红；不要自己拼错误文案
    // r.maxQty 给了"最多能买多少"，r.unitPrice 给了报价
}
```

---

## 8. 第六步：弹窗（事件选项 / 周报）

### 8.1 事件弹窗

```cpp
// 事件对象是 const GameEvent*，生命周期由 EventScheduler 里的 all_ 持有，短时间借指针是安全的
const GameEvent& ev = *modalEvent;

drawDim();                            // 半透明黑底
drawPanel();                          // 面板
drawText(ev.name, 24);                // 标题
drawWrapped(ev.text, 17);             // 正文（自己折行，见 8.3）
for (std::size_t i = 0; i < ev.choices.size(); ++i) {
    addButton(rectFor(i), ev.choices[i].text, [&, i] {
        feedback = Session::applyChoice(*ctx, *modalEvent, static_cast<int>(i));
        modalEvent = nullptr;         // 关闭弹窗
        afterTurn();                  // 事件可能耗行动点/引发破产
    });
}
```

要点：

- 选项的**效果**（加钱、加好感、扣体力…）全部由 `Session::applyChoice` 执行，你不用关心。
- 一次性事件的 flag、随机事件冷却，`applyChoice` 里都会登记（`ctx.flags->set("evt_done_"+id)`、`events->markTriggered`）。
- `applyChoice` 返回的字符串是多行（`\n` 分隔），显示前压成一行或按行拆开。

### 8.2 周报

```cpp
// 周结算后
reportLines = rep.lines;
reportLines.push_back("现金 ￥" + std::to_string(rep.moneyBefore) + " → ￥" +
                      std::to_string(rep.moneyAfter));
// 玩家点"继续" → 关周报 → 若有 nextWeekEvent 就弹它
```

### 8.3 中文折行

SFML 3 的 `sf::Text` **不会自动换行**（没有 `setTextWidth`）。两个做法：

1. **手动按字符数切**（样例用的，够用但要小心 UTF-8 多字节）：

```cpp
std::vector<std::string> wrap(const std::string& s, std::size_t perLine) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < s.size()) {
        std::size_t len = perLine;
        // 不要把一个 UTF-8 汉字切成两半：续字节是 10xxxxxx
        while (i + len < s.size() && (static_cast<unsigned char>(s[i + len]) & 0xC0) == 0x80) ++len;
        out.push_back(s.substr(i, len));
        i += len;
    }
    return out;
}
```

2. **按像素宽度切**：用 `sf::Text::getLocalBounds()` 逐字累加，超宽就换行（更精确，稍复杂）。

---

## 9. 第七步：行情表与 K 线图

### 9.1 行情表

```cpp
for (const Market::Listing& li : ctx->market->listAt(ctx->locationId)) {
    li.goods->name;     // 商品名
    li.buyPrice;        // 买价（此地点不卖时没意义）
    li.sellPrice;       // 卖价
    li.quotaLeft;       // 今日剩余限购（每日刷新）
    li.canBuy;          // 此地点是否出售
    ctx->market->trendArrow(loc, id);   // "▲" "▼" "─" 三个字符
}
```

布局建议：**用固定 x 坐标画每一列**，不要用空格对齐（中文字符宽度不等，空格对齐在 GUI 里一定歪）。

### 9.2 K 线（蜡烛图）

数据来自 `ctx.stock->bars()`（`std::vector<StockBar>`，每根含 `o/h/l/c`）。

坐标映射（样例的写法）：

```cpp
// 1) 取最近 N 根（样例 40 根）
std::size_t first = bars.size() > 40 ? bars.size() - 40 : 0;

// 2) 找这一段的最低/最高
double lo = bars[first].l, hi = bars[first].h;
for (std::size_t i = first; i < bars.size(); ++i) {
    lo = std::min(lo, bars[i].l);
    hi = std::max(hi, bars[i].h);
}
if (hi - lo < 1e-6) hi = lo + 1.0;                  // 防止除零（只有一根 K 线时会遇到）

// 3) 价格 → 像素（注意 y 轴向下，所以要 1 - ratio）
auto yOf = [&](double price) {
    return chart.position.y + chart.size.y *
           (1.f - static_cast<float>((price - lo) / (hi - lo)));
};

// 4) 每根：影线（1px 竖条）+ 实体（矩形），红涨绿跌
float slotW = chart.size.x / float(bars.size() - first);
for (std::size_t i = first; i < bars.size(); ++i) {
    const StockBar& b = bars[i];
    float x = chart.position.x + float(i - first) * slotW;
    sf::Color c = (b.c >= b.o) ? sf::Color(230, 80, 80) : sf::Color(90, 200, 130);

    sf::RectangleShape wick({1.f, std::max(1.f, yOf(b.l) - yOf(b.h))});
    wick.setPosition({x + slotW * 0.5f, yOf(b.h)});
    wick.setFillColor(c);
    window.draw(wick);

    float top = std::min(yOf(b.o), yOf(b.c));
    sf::RectangleShape body({std::max(2.f, slotW * 0.7f),
                             std::max(2.f, std::abs(yOf(b.o) - yOf(b.c)))});
    body.setPosition({x + slotW * 0.15f, top});
    body.setFillColor(c);
    window.draw(body);
}
```

### 9.3 炒股按钮与文案

```cpp
ctx->stock->price();          // 现价（= 最新收盘）
ctx->stock->shares();         // 持仓股数
ctx->stock->avgCost();        // 成本价
ctx->stock->positionValue();  // 市值
ctx->stock->loan();           // 融资负债
ctx->stock->leverage();       // 当前杠杆（1/2/5）
ctx->stock->leverageOptions();// 可选杠杆列表
ctx->stock->effectiveFailProb(*ctx);  // 持仓时下一根收阴概率（可以画成"风险条"）
ctx->stock->notice();         // 爆仓等系统提示

ctx->stock->buy(*ctx, 500);       // 投入 500 元（按当前杠杆）
ctx->stock->sellAll(*ctx);        // 清仓
ctx->stock->setLeverage(2);       // 空仓时才能切
Session::runAction(*ctx, LearnStockCommand{});  // 学股市知识（耗体力+行动点）
```

> 买卖**不耗行动点**，但每次耗 15 点体力（`staminaStockCost`）；体力不足会返回失败，记得把 `msg` 显示出来。

---

## 10. 第八步：存档、结局、重开

### 10.1 存档（照抄 `Game::saveGame`）

```cpp
Json data = ctx->toJson();          // 各系统的状态打包成一个 JSON
data["version"] = 1;                // 版本号，SaveManager::load 会校验
data["rng"] = rng.toJson();         // 随机状态也存，读档后序列一致
data["meta"]["week"] = ctx->time->week();
data["meta"]["money"] = ctx->player->wallet().get();
std::string err;
if (!saves.save(1, data, &err)) feedback = "存档失败: " + err;
```

### 10.2 读档

```cpp
Json data = saves.load(1, &err);
if (data.is_null()) { feedback = "读档失败: " + err; return; }
ctx->loadFromJson(data);
if (data.contains("rng")) rng.fromJson(data["rng"]);
```

注意：读档后要把你的界面状态（弹窗、周报）全部清空，并把场景切回校园。

### 10.3 结局

```cpp
const EndingDef* e = EndingJudge::judge(*ctx);   // 永不返回空
drawText("结局 ·《" + e->title + "》");
drawText(e->text);                                // 长文按 8.3 折行
// 想显示期末数据就再读一次 GoalSnapshot / trade->estimatePortfolioValue(*ctx)
```

破产结局是 `priority: 0`，一置位 `bankrupt` flag 就优先命中；所以**炒股操作后要立刻检查** `ctx->flags->has("bankrupt")`。

### 10.4 重开

```cpp
ctx = std::make_unique<GameContext>(config, rng, bus);
ctx->initNewGame();
ending = nullptr; modalEvent = nullptr; reportLines.clear();
```

---

## 11. 第九步：工程化（让它像个游戏）

### 11.1 场景管理：用一个枚举 + 一个 `switch`，别急着上框架

```cpp
enum class Scene { Title, Campus, Market, Stock, Event, Report, Ending, SaveLoad };
Scene scene = Scene::Title;

void update(float dt)  { switch (scene) { /* ... */ } }
void draw()            { switch (scene) { /* 每个场景自己的 draw */ } }
```

等场景多了（>8 个）再抽成 `class GuiScene { virtual void onEnter/update/draw/handleEvent }`，思路和控制台的 `IScreen` 一样，但**不要直接继承 `IScreen`**（它的 `handleInput(std::string)` 不适合鼠标）。

### 11.2 资源管理：一个 `AssetManager`

`sf::Font/sf::Texture` 是**重资源**，不要每帧加载、也不要随手拷贝；用 `std::unordered_map<std::string, std::unique_ptr<sf::Font>>` 缓存（`unique_ptr` 能避开拷贝语义的坑）。

```cpp
class Assets {
public:
    sf::Font& font(const std::string& path) {
        auto it = fonts.find(path);
        if (it != fonts.end()) return *it->second;
        auto f = std::make_unique<sf::Font>();
        if (!f->openFromFile(path)) throw std::runtime_error("字体加载失败: " + path);
        auto* raw = f.get();
        fonts.emplace(path, std::move(f));
        return *raw;
    }
private:
    std::unordered_map<std::string, std::unique_ptr<sf::Font>> fonts;
};
```

### 11.3 动画：用 `sf::Clock`，不要用帧数

```cpp
sf::Clock clock;
float dt = clock.restart().asSeconds();   // 每帧的秒数
fade = std::clamp(fade + dt * 2.f, 0.f, 1.f);
```

### 11.4 音效（可选加分）

```cpp
sf::SoundBuffer buf;
buf.loadFromFile("assets/coin.wav");
sf::Sound sound(buf);          // 注意：buffer 必须活得比 sound 久
sound.play();
```

### 11.5 窗口自适应

固定 1280×720 最省事；要支持缩放就用 `sf::View` 做黑边（letterbox），避免按钮坐标随窗口变：

```cpp
sf::View view(sf::FloatRect({0.f, 0.f}, {1280.f, 720.f}));
window.setView(view);   // 内部逻辑坐标永远是 1280×720
```

### 11.6 输入焦点

弹窗打开时，**屏蔽下层按钮**（样例用 `blocked()` 判断）；否则玩家能在事件弹窗后面偷偷买卖。

---

## 12. 完整样例：怎么编译运行

样例位置：`gui/`（仓库根目录下）

```text
gui/
├── main_gui.cpp    ← 约 590 行，含 HUD / 地点 / 市场 / K 线 / 事件 / 周报 / 结局 / 存档
├── CMakeLists.txt  ← 把 ../src 编成 huangpu_core，链接 SFML::Graphics，拷贝 data/ 与 DLL
└── README.md       ← 构建与操作说明
```

已经打包好的可执行版（含 SFML DLL 和 `data/`）在 `dist/gui-demo-win64/`，双击 `huangpu_gui.exe` 就能玩。

### 12.1 编译（在 `gui/` 目录）

```bat
call "D:\vision studio\VC\Auxiliary\Build\vcvars64.bat"
cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release ^
      -DSFML_ROOT="D:/cpp_project/SFML-3.1.0"
cmake --build build
build\huangpu_gui.exe
```

`CMakeLists.txt` 里 `GAME_DIR` 默认就是上一级目录（`protect_s/`），一般不用改；`SFML_ROOT` 默认指向本机路径，换机器时用 `-D` 覆盖。`POST_BUILD` 会把 `../data` 和 SFML DLL 拷到 `build/`，所以构建完直接能跑。

> **方案 3：不想单开工程？** 仓库根的 `CMakeLists.txt` **已经内置了** `huangpu_gui` 目标（`huangpu_core` 已经存在），并把它设成了 Visual Studio 的默认启动项；找不到 SFML 时会打印提示并自动跳过，不影响控制台版。所以通常直接：
>
> ```bat
> cd protect_s
> cmake -S . -B build -A x64 -DSFML_ROOT="D:/cpp_project/SFML-3.1.0"
> cmake --build build --config Release
> build\Release\huangpu_gui.exe
> ```
>
> 如果你想自己加，最小片段是：
>
> ```cmake
> set(SFML_DIR "D:/cpp_project/SFML-3.1.0/lib/cmake/SFML")
> find_package(SFML 3 COMPONENTS Graphics REQUIRED)
> add_executable(huangpu_gui gui/main_gui.cpp)
> target_link_libraries(huangpu_gui PRIVATE huangpu_core SFML::Graphics)
> add_custom_command(TARGET huangpu_gui POST_BUILD
>     COMMAND ${CMAKE_COMMAND} -E copy_directory
>             "D:/cpp_project/SFML-3.1.0/bin" $<TARGET_FILE_DIR:huangpu_gui>)
> set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT huangpu_gui)
> ```
>
> 注意 `main/` 目录已经被 `list(FILTER ... EXCLUDE REGEX ".*/main/.*")` 排除在 `huangpu_core` 之外，所以 GUI 源码放在 `gui/`（或 `main/`）都不会被重复编译。

### 12.2 操作

- 左栏：点地点移动（耗 1 行动点）
- 中栏：买/卖（不耗行动点）
- 右栏：买入 500 / 清仓 / 学股经 / 切杠杆
- 底部：结束本周 / 新游戏；F5 存档、F9 读档
- 行动点耗尽会自动结算并弹周报；学期结束 → 结局页

样例还带两个"测试开关"（正式版可删）：

```bat
huangpu_gui.exe --frames 60   :: 跑 60 帧后自动退出，并在当前目录写 screenshot.png
huangpu_gui.exe --data D:/cpp_project/protect_s/data
```

`--frames` 模式下会自动跳过事件/周报弹窗（方便截图和 CI 冒烟测试），截图必须在 `window.display()` 之前抓取（原因见第 13 节"截图全白"）。

### 12.3 样例里值得抄的四段

| 功能 | 位置（`main_gui.cpp`） | 看点 |
| --- | --- | --- |
| UTF-8 文本 | `u8()/makeText()` | 一行解决中文乱码 |
| 按钮框架 | `struct Button` + `layoutButtons()` + `drawButtons(from,to)` | 每帧重建、悬停高亮、弹窗只画新增按钮 |
| K 线 | `drawStockPanel()` | 价格→像素映射、红涨绿跌、只有一根 K 线时的除零兜底 |
| 流程 | `doCommand/afterTurn/endWeek` | 复刻 `Game` 的 40 行控制流程 |

### 12.4 已知可改进点（留给你的加分项）

- 行情表没有滚动条（12 个商品刚好放得下，以后加商品要加滚动）。
- 事件正文按字符数折行，不是按像素（长段落会有参差）。
- 没做窗口缩放/全屏、没有音效、没有转场动画。
- 截图用的 `--frames N` 是测试后门，正式版可以删掉。

---

## 13. 排错手册

| 现象 | 原因 | 解决 |
| --- | --- | --- |
| 双击 exe 弹"找不到 sfml-graphics-3.dll" | DLL 没在 exe 旁边 | 把 `SFML-3.1.0/bin/*.dll` 拷到 exe 目录（样例 CMake 已自动拷） |
| 启动即 0xc000007b | 32/64 位不匹配 | 统一 x64；确认用的是 MSVC 版 SFML，不是 MinGW 版 |
| `find_package(SFML 3)` 报 Could not find | `SFML_DIR` 没设对 | `set(SFML_DIR "<SFML>/lib/cmake/SFML")` |
| 链接错误 `LNK2019 sfml::...` | 链接了错误配置（Debug 用了 release lib） | 用同一个 `cmake --build` 配置；或 `-DCMAKE_BUILD_TYPE=Debug` 重建 |
| 中文变 `????` / 乱码 | 没走 `sf::String::fromUtf8` | 用 4.3 的 `u8()` |
| 编译报 `C2001: 常量中有换行符` | 源文件 UTF-8 但 MSVC 没 `/utf-8` | `add_compile_options(/utf-8)`（所有目标） |
| 个别符号变 `□` | 字体缺字形 | 换符号（`¥`→`￥`）或换字体 |
| 窗口黑屏/白屏 | 没 `clear()` 或没 `display()`；或画在错误坐标（窗口外） | 检查 `window.clear()` → 绘制 → `window.display()` 顺序 |
| 截图全白 | 在 `display()` 之后读缓冲（内容已交换） | 截图必须在 `display()` **之前**（样例的 `screenshot()`） |
| 文字被按钮底板盖住 | 先画文字后画底板 | 同一按钮的文字和底板一起画（6.4） |
| 点按钮没反应 | 点在上一帧的按钮表上；或弹窗没屏蔽下层 | 每帧重建按钮；`blocked()` 判断 |
| 游戏卡在开学事件 | 第 1 周固定事件没处理 | 新局后立即 `fixedForWeek(1, ctx)` 并弹窗（样例 `newGame()`） |
| 周结算后画面不更新 | `GoalSnapshot` 是拉取式 | 每次行动/结算后重新 `snapshot()`（或每帧取，很便宜） |

---

## 14. 两周开发排期与验收清单

### 第 1 周：能看能点

- [ ] 窗口 + 主循环 + 中文字体（第 3、4 节）
- [ ] 校园 HUD：周数/行动点/现金/总资产/平时分/体力/背包（第 5 节）
- [ ] 地点切换 + 移动（`MoveCommand`）
- [ ] 市场表 + 买/卖按钮（`TradeSystem`）
- [ ] 行动点耗尽 → 周结算 → 周报（第 7 节）
- [ ] 事件弹窗 + 选项（第 8 节）

### 第 2 周：玩得下去 + 好看

- [ ] 炒股页：K 线 + 买入/清仓/杠杆/学股经（第 9 节）
- [ ] 背包页（`inventory().items()` + 均价 + 本地卖价）
- [ ] 存/读档界面（4 槽，`SaveManager::listSlots()` 有现成摘要）
- [ ] 结局页 + 重开（第 10 节）
- [ ] 视觉打磨：统一配色、面板圆角/描边、悬停高亮、数字滚动动画（可选）
- [ ] 音效（可选加分）
- [ ] 用固定种子跑一遍全流程，确认和 `huangpu_simulate` 的规则一致（同一 `GameContext`，天然一致）

### 验收时可以这么说

> GUI 只依赖 `GameContext` 的公开接口和 `GoalTracker` 的只读快照，逻辑层零改动；
> 控制台版保留作为回归测试，两者共用同一套 `Session/WeekSettlement/TradeSystem`，所以"界面不同、规则相同"。

---

## 附录 A：SFML 2.x → 3.1 对照表（照抄老教程会踩的坑）

| 2.x 写法 | 3.1 写法 |
| --- | --- |
| `sf::VideoMode(1280, 720)` | `sf::VideoMode({1280u, 720u})` |
| `while (window.pollEvent(event))` | `while (const std::optional<sf::Event> e = window.pollEvent())` |
| `event.type == sf::Event::Closed` | `e->is<sf::Event::Closed>()` |
| `event.mouseButton.x` | `e->getIf<sf::Event::MouseButtonPressed>()->position.x` |
| `sf::Keyboard::Escape` | `sf::Keyboard::Key::Escape` |
| `font.loadFromFile(...)` | `font.openFromFile(...)` |
| `text.setFont(font); text.setString(...)` | `sf::Text text(font, str, size)`（构造时给字体） |
| `sf::String(std::string)`（按本地编码） | `sf::String::fromUtf8(begin, end)` |
| `sf::FloatRect(x, y, w, h)` | `sf::FloatRect({x, y}, {w, h})` |
| `sf::Texture tex(w, h)` | `sf::Texture tex; tex.resize({w, h});` |
| `sf::Sprite sp; sp.setTexture(tex);` | `sf::Sprite sp(tex);` |
| `sf::Mouse::Left` | `sf::Mouse::Button::Left` |
| `sf::IntRect` 的 `left/top/width/height` | `position/size`（`Vector2i/Vector2u`） |

## 附录 B：和组员 C 的接口约定（别踩线）

- 只读：`GoalTracker::snapshot()`、`Market::listAt/buyPrice/sellPrice`、`StockSystem::bars/price/shares/loan`、`Inventory::items`、`TimeSystem::week/actionsLeft`。
- 可写：`Session::runAction`、`Session::applyChoice`、`TradeSystem::buy/sell`、`StockSystem::buy/sellAll/setLeverage`、`Wallet/inventory/energy` 的公开方法（但**尽量通过系统方法**，别直接动钱包）。
- 事件订阅：想"状态一变就刷新"，可以 `bus.subscribe<TradeCompletedEvent>` / `WeekStartedEvent`；记得保存 `HandlerId` 并在析构时 `unsubscribe`（或者干脆每帧调 `snapshot()`，更省心）。
