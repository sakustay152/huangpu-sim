# 《黄埔江上又一人》代码导读 —— 写给 C++ 新手

> 面向：刚学完 C++ 语法、第一次读"多人合作 + 分层架构"项目的人。
> 目标：读完后你能回答三个问题 —— ①程序从哪里跑起来？②一次点击/一次买卖/一周结算到底发生了什么？③我想改个东西该动哪个文件？
>
> 配套文档：`02-SFML图形界面教程.md`（你负责的 GUI 部分）。
> 本文所有结论都对着 `protect_s/` 里的真实代码，凡不确定的地方都标了文件名和函数名，方便你翻过去核对。

---

## 0. 先看结论：这个项目是什么形状

一句话：**一个只有 C++ 标准库（+ 内置 JSON 库）的模拟经营游戏，逻辑层和界面层被彻底分开。**

```text
             main/main_console.cpp        ← 入口：读参数、建 Game、跑主循环
                     │
                     ▼
             core/Game                   ← 主循环 + 流程编排（存档/周结算/弹窗队列）
             ┌───────┴────────┐
             ▼                ▼
      ui/Screens（界面）   core/GameContext（组合根）
      ConsoleScreen 子类        │ 持有 8 个系统
             │                ▼
             └──────► economy/ player/ events/ story/ time/ save/ stock
                               │
                               ▼
                      data/*.json（数值、商品、事件、结局）
```

两条铁律（`docs/组长交付说明.md` 第 2 节）：

1. **`GameContext` 是唯一组合点**：各系统互相 `#include` 头文件很少，大多靠前向声明 + 通过 `GameContext` 访问彼此，所以没有循环依赖。
2. **界面层只调 `Game` 的公共方法**（或 `GameContext` 上各系统的公开方法），绝不直接改内部状态。

这两条对你是好消息：**你做 SFML 界面时，逻辑代码一行都不用改**（详见第二篇文档）。

---

## 1. 10 分钟把它跑起来

### 1.1 两条构建路线

| 路线 | 命令 | 适用 |
| --- | --- | --- |
| MSVC 直编（快） | `build.bat` | 只有 Visual Studio、不想碰 CMake |
| CMake | `cmake -S . -B build -A x64 && cmake --build build --config Release` | 用 CLion/VS Code/其它机器 |

产物都在 `build/`：

```bat
huangpu_sim.exe        :: 控制台版游戏（本次要换成你的 SFML 版）
huangpu_simulate.exe   :: 无界面跑批模拟器（报告数据来源）
huangpu_tests.exe      :: 规则测试（当前 111 项断言）
```

### 1.2 运行参数

```bat
huangpu_sim.exe --seed 20260901
huangpu_sim.exe --data data          :: 指定数据目录（默认 data，找不到会试 ../data）
huangpu_simulate.exe --simulate 200 --seed 42 --strategy all --out sim_result.csv
huangpu_tests.exe                    :: 输出 111/111 通过
```

> 注意：`build.bat` 里写死的 `VSDIR` 可能和你机器上的 Visual Studio 安装路径不同，第一次跑如果报“找不到 vcvars64.bat”，改那个变量即可。

### 1.3 目录地图（先记住这 6 行）

```text
protect_s/
├── include/   ← 49 个头文件：所有类的"说明书"（声明）
├── src/       ← 36 个源文件：所有类的"实现"（定义）
├── main/      ← 2 个入口：控制台游戏 / headless 模拟器
├── tests/     ← 1 个测试文件：111 项断言
├── data/      ← 6 个 JSON：数值、商品、地点、事件、NPC、结局
└── third_party/nlohmann/json.hpp  ← 单头 JSON 库（离线可用）
```

**新手最容易犯的错**：只看 `src/` 不看 `include/`。这个项目把"类长什么样"全放在 `include/`，把"怎么实现"放在 `src/`。读代码时按 `include/X.h` → `src/X.cpp` 成对看，效率最高。

---

## 2. 读代码前，先把这 12 个 C++ 概念对上号

这一节不是语法教程，而是"这个概念在本项目里长什么样"。每个都给了真实片段和出处。

### 2.1 头文件、`#pragma once`、`#include`

```cpp
// include/player/Wallet.h
#pragma once          // 防止同一个头文件被重复包含
#include "core/ISaveable.h"
```

- `.h` 只放**声明**（类长什么样、函数签名），`.cpp` 放**实现**（函数体）。
- `#include "core/ISaveable.h"` 里的路径是相对于 `include/` 的（CMake 里 `include_directories(include)`）。
- 头文件里尽量只 `#include` 真正需要的；能用**前向声明**（`class Player;`）就别 `#include`，这样能加快编译、避免循环依赖。`GameContext.h` 就是典型：它只前向声明了 9 个系统类。

### 2.2 声明 vs 定义、构造函数 / 析构函数

```cpp
// include/core/Game.h
class Game {
public:
    Game(const std::string& dataDir, const std::string& saveDir, std::uint64_t seed); // 声明
    ~Game();  // 注意：析构函数只在 .cpp 里定义
private:
    std::unique_ptr<GameContext> ctx_;   // 只有前向声明时，这里必须是 unique_ptr
};
```

```cpp
// src/core/Game.cpp
Game::Game(const std::string& dataDir, const std::string& saveDir, std::uint64_t seed)
    : config_(dataDir), rng_(seed), saves_(saveDir) {}   // 初始化列表
Game::~Game() = default;   // 放到这里，因为这时 GameContext 已是完整类型
```

**为什么析构函数要写在 .cpp？** 因为 `std::unique_ptr<GameContext>` 析构时需要 `GameContext` 的完整定义。头文件里只有前向声明，如果析构函数在头文件里内联生成，编译器会报“不完整类型”。这是 C++ 新手最常见的坑之一（`Effect.h` 的 `IfEffect::~IfEffect()` 同理）。

### 2.3 引用 `&`、`const`、值传递

```cpp
// 参数用 const 引用：不拷贝，且承诺"我不改你"
Market(const ConfigManager& cfg, Random& rng);   // rng 不是 const：Market 要摇随机数
```

- `const ConfigManager&`：只读，且避免拷贝整个配置对象。
- `Random&`：要改它内部状态（推进随机序列），所以不能 const。
- 返回 `const std::vector<Listing>&`：把内部容器借给你看，不拷贝；你也别想改它。

项目里几乎所有"传对象"都用引用，只有小类型（int/double/enum）用值。

### 2.4 指针、`unique_ptr`、所有权

项目里**几乎没有裸 `new`/`delete`**，全部用 `std::unique_ptr` 表达"我拥有它"：

```cpp
std::unique_ptr<Player> player;   // GameContext 拥有 Player，上下文死它就死
std::vector<std::unique_ptr<IScreen>> stack_;  // 屏幕栈拥有屏幕
```

```cpp
// 转移所有权：std::move 之后 screen 变空
screens_.push(std::move(screen));
```

```cpp
// 观察者（只借用，不拥有）：用裸指针或引用
IScreen* top() const { return stack_.empty() ? nullptr : stack_.back().get(); }
```

记住三句话：
- `unique_ptr` = 独占所有权，不能拷贝，只能 `std::move`。
- 裸指针 `T*` 在这个项目里基本只表示"借我用一下，我不负责释放"。
- 用 `.get()` 从 `unique_ptr` 取出裸指针。

### 2.5 类、`public` / `private`、封装

```cpp
// include/player/Wallet.h —— 钱只能通过 add/spend/charge 改
class Wallet : public ISaveable {
public:
    int get() const { return money_; }
    bool spend(int amount) {                 // 余额不足：返回 false 且不扣
        if (amount < 0 || money_ < amount) return false;
        money_ -= amount;
        return true;
    }
    void charge(int amount) { if (amount > 0) money_ -= amount; } // 唯一允许负债的入口
private:
    int money_ = 0;                          // 外部改不到
};
```

**封装的价值**：整个游戏里"现金变负"只可能发生在 `charge()` 一个地方（炒股爆仓），测试就能精确验证这条不变量。

### 2.6 继承、虚函数、多态

项目里 8 个"冻结接口"就是多态的骨架：

```cpp
class IScreen {                    // include/core/IScreen.h
public:
    virtual ~IScreen() = default;
    virtual const char* id() const = 0;
    virtual void render() = 0;
    virtual void handleInput(const std::string& input) = 0;
    virtual bool isModal() const { return false; }
};
```

```cpp
class MarketScreen : public ConsoleScreen {   // include/ui/Screens.h
    const char* id() const override { return "market"; }
protected:
    void draw() override;                     // 注意：这里重写的是 ConsoleScreen::draw
    void handleInput(const std::string& in) override;
};
```

- `= 0` 叫**纯虚函数**：接口类自己不能实例化，子类必须实现。
- `override` 让编译器替你检查"是不是真的重写了基类虚函数"（写错函数名会直接报错，而不是悄悄变成新函数）。
- 调用时只认基类指针：`screens_.top()->render()` 会自动调到正确的子类实现。

### 2.7 组合优先于继承

```cpp
// include/player/Player.h
class Player : public ISaveable {
private:
    Wallet wallet_;        // Player 拥有钱包
    Inventory inventory_;  // 拥有背包
    EnergySystem energy_;  // 拥有体力
    StudySystem study_;    // 拥有学业
};
```

`Player` 不是"是一种钱包"，而是"有一个钱包" —— 所以用成员变量（组合），而不是继承。这是 OOP 里最重要的取舍之一。

### 2.8 模板（泛型）

```cpp
// include/util/JsonUtil.h —— 带默认值的字段读取
template <typename T>
T getOr(const Json& j, const char* key, T def) {
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def;
    try { return it->get<T>(); } catch (...) { return def; }
}
```

```cpp
// include/core/EventBus.h —— 按事件类型订阅
template <typename E>
HandlerId subscribe(std::function<void(const E&)> handler);
```

模板 = "写一次，编译器按类型生成多份"。`getOr<int>`、`getOr<std::string>`、`subscribe<TradeCompletedEvent>` 都是实例化。

### 2.9 STL 容器怎么选（项目里有真实用途）

| 容器 | 项目里的用途 | 为什么选它 |
| --- | --- | --- |
| `std::vector` | 商品列表、K 线序列、屏幕栈 | 连续内存、遍历快、尾插快 |
| `std::map` | 地点→日薪、NPC→好感、事件 id→冷却 | 需要按 key 有序/稳定遍历 |
| `std::unordered_map` | 事件类型→订阅者列表 | 只按 key 查，不关心顺序，更快 |
| `std::set` | 剧情 flag | 去重 + 快速 `count` |
| `std::deque` | 待弹窗队列 | 头尾都要 push/pop |
| `std::function` | 按钮/订阅回调 | 类型擦除，能存 lambda |

再配 `std::algorithm`：`std::find`（找商品是否在此地有售）、`std::min/std::max`（限购/容量/现金取最小）、`std::sort`（结局按 priority 排序）、`std::clamp`（体力/分数钳制）。

### 2.10 异常 vs 错误码：这个项目的分工很明确

| 场景 | 方式 | 例子 |
| --- | --- | --- |
| 启动时数据错误 | **抛异常**（fail fast） | `ConfigManager::fail()`：商品引用不存在的地点 |
| 玩家操作失败 | **返回值 + 错误码** | `TradeResult{ok, msg, code}`、`ActionResult{ok, msg}` |
| 读档坏档 | **返回值 + 错误字符串** | `SaveManager::load(slot, &err)` 返回 null |

为什么不用异常做流程控制？因为"钱不够"是**正常游戏结果**，不是程序错误；而且模拟器要跑几十万次，异常开销和可读性都不划算。

### 2.11 JSON 与数据驱动

所有数值、商品、事件、结局都在 `data/*.json`，代码里**不硬编码**：

```json
{ "id": "coffee_ticket", "name": "咖啡券", "basePrice": 12, "spread": 0.08,
  "slots": 1, "limitPerDay": 40, "soldAt": ["store", "canteen"],
  "locFactor": { "store": 0.8, "library": 1.2 }, "peakWeeks": [9, 15, 16, 17, 18] }
```

好处：改数值不用重编译（策划/D 同学可以直接改）；坏数据在启动时就被 `ConfigManager` 的交叉校验拦住。

### 2.12 命名空间与 `using`

```cpp
namespace ju { Json loadFile(const std::string& path); }   // util/JsonUtil.h
namespace strutil { std::string trim(const std::string& s); } // util/StringUtils.h
namespace console { void init(); }                          // util/Console.h
using Json = nlohmann::json;                                // util/Json.h：全项目统一入口
```

项目**没有** `using namespace std;`，而是显式写 `std::`，避免名字污染。

---

## 3. 逐文件导读（按"依赖顺序"读，别按字母序）

> 阅读建议：先读第 3 节的 **3.1 基础设施**，再读 **3.2 核心**，然后挑你关心的模块。
> 每个文件给三样东西：**职责 / 先看哪里 / 新手疑问**。

### 3.1 基础设施（util + core 的底座）

| 文件 | 职责 | 先看哪里 | 新手疑问 |
| --- | --- | --- | --- |
| `include/util/Json.h` + `src/util/JsonUtil.cpp` | 统一 JSON 入口；`getOr` 带默认值读取；`loadFile/saveFile` | `getOr` 模板 | 为什么允许 JSON 里有 `//` 注释？→ 解析时开了 `ignore_comments` |
| `include/util/StringUtils.h` | UTF-8 显示宽度、补齐、切分、trim、转小写 | `displayWidth` | 为什么中文算 2 列？→ 控制台表格对齐 |
| `include/util/Console.h` | Windows 控制台初始化、ANSI 颜色、鼠标事件 | `InteractiveGuard`（RAII） | 这是控制台版专用，你做 GUI 后可以和 `ui/` 一起退役 |
| `include/core/ConfigDefs.h` | 5 个配置结构体（`BalanceDef/GoodsDef/LocationDef/NpcDef/EndingDef`） | `BalanceDef` 字段 | 所有数值默认值都在这，和 `data/balance.json` 对应 |
| `include/core/ConfigManager.h` | 启动时读 6 个 JSON + 交叉校验 | 构造函数末尾的校验块 | 为什么启动就崩？→ 数据引用错了，`fail()` 抛异常 |
| `include/core/Random.h` | splitmix64 可复现随机；状态可存档 | `next()` | 为什么不用 `std::rand`？→ 不可复现、不可序列化 |
| `include/core/ISaveable.h` | `toJson()/fromJson()` 接口 | 两行 | 所有进存档的系统都实现它 |
| `include/core/EventBus.h` | 类型安全的发布/订阅（Observer） | `subscribe/publish/unsubscribe` | 为什么 `publish` 要先拷贝一份订阅者？→ 允许回调里再订阅/退订 |
| `include/core/DomainEvents.h` | 4 种事件载荷 | 4 个 struct | `TradeCompleted` 谁发谁收？→ `TradeSystem` 发，`Player` 记账 |

### 3.2 核心骨架（一定要读透）

| 文件 | 职责 | 先看哪里 | 新手疑问 |
| --- | --- | --- | --- |
| `include/core/GameContext.h` + `src/core/GameContext.cpp` | **组合根**：8 个系统的组装、事件接线、存档聚合 | 构造函数里的 8 个 `make_unique`、`wireSubscriptions`、`toJson/loadFromJson` | 为什么用依赖注入不用单例？→ 可测试、可多实例（模拟器每局一个） |
| `include/core/Game.h` + `src/core/Game.cpp` | 主循环、流程编排（新游戏/存读档/行动/周结算/破产/结局） | `run()`、`performAction()`、`requestEndWeek()`、`resolveFlow()` | 为什么 `resolveFlow` 要 `flushGraveyard`？→ 屏幕延迟销毁 |
| `include/core/IScreen.h` | 屏幕接口（5 个方法） | 整个文件 | 你写 GUI 时要么实现它，要么另起一套场景管理 |
| `include/core/ScreenManager.h` | 屏幕栈 + 延迟销毁 | `pop/push/flushGraveyard` | 为什么不在 `pop` 里直接删？→ 屏幕可能在自己的 `handleInput` 里弹自己 |
| `include/core/Session.h` + `src/core/Session.cpp` | **一次行动**的完整管道（游戏与模拟器共用） | `runAction()` | 行动点、行情日刷新、股价走一格、摇事件都在这里 |
| `include/core/WeekSettlement.h` + `.cpp` | 周日结算（模板方法，8 个步骤） | `run()` 的调用顺序 | 为什么用虚函数分步？→ B/C/D 可以只改一步 |
| `include/core/ICommand.h` + `include/actions/Commands.h` | 行动命令（Command 模式） | `ActionResult` | 为什么行动要封装成类？→ 可记录、可回放、校验内聚 |
| `include/core/IPriceModel.h` | 价格模型接口 | `PriceContext` | 价格为什么要分层？→ 见下一节装饰器 |

### 3.3 数值与玩法系统

| 文件 | 职责 | 先看哪里 | 新手疑问 |
| --- | --- | --- | --- |
| `include/economy/Market.h` + `src/economy/Market.cpp` | 买卖价、趋势、噪声、冲击、限购、情报 | `midPrice/buyPrice/sellPrice`、`onWeekStart`、`rollRumor` | 为什么买价 = 中间价×(1+spread)、卖价 = ×(1−spread)？→ 价差就是你的交易成本 |
| `include/economy/PriceModels.h` + `.cpp` | 价格因子链（Strategy + Decorator） | `BasePriceModel`、`PriceDecorator`、`buildDefaultPriceChain` | 新增因子怎么做？→ 继承 `PriceDecorator` 写一个 `factor()`，插进链子 |
| `include/player/Wallet.h` | 钱包（封装"钱不为负"） | `spend/charge` | 负数什么时候合法？→ 只有爆仓债务 |
| `include/player/Inventory.h` + `.cpp` | 背包：格子、堆叠、加权平均成本 | `add`（加权均价公式）、`usedSlots` | 均价有什么用？→ 卖出时算盈亏 |
| `include/player/Player.h` + `.cpp` | 玩家：组合钱包/背包/体力/学业 + 股力 + 流水 | `onTradeCompleted` | 流水为什么在 Player 里？→ Observer 的订阅方 |
| `include/player/Energy.h` | 体力（炒股/熬夜消耗，休息/周结算恢复） | `spend/isLow` | 体力不够会怎样？→ 炒股拒绝、打工收益减半、熬夜退化 |
| `include/player/StudySystem.h` + `.cpp` | 学业：平时分、期中警告、期末挂科、奖学金 | `study()`、`onWeekEnd()` | 为什么 `msg` 是出参？→ 调用方复用一个 string，避免每帧分配 |
| `include/player/JobSystem.h` + `.cpp` | 打工：岗位、日薪、体力、学长加成 | `work()` | 体力不足为什么不禁止打工？→ 防止 Bot 卡死 |
| `include/player/TradeSystem.h` + `.cpp` | 买卖：地点/限购/容量/现金四重校验 | `buy()` 的分步注释、`estimatePortfolioValue` | 为什么失败也给 `maxQty/unitPrice`？→ UI 能提示"最多买 X 件" |
| `include/player/GoalTracker.h` + `.cpp` | **给 UI 的只读快照** `GoalSnapshot` | `snapshot()` | 为什么不让 UI 自己算总资产？→ 会和结局判定漂移（见 `docs/C-给E的数据契约.md`） |
| `include/player/TradeError.h` | 交易失败原因枚举 | 8 个枚举值 | UI 可以按错误码放音效/图标 |
| `include/stock/StockSystem.h` + `.cpp` | 炒股：K 线、杠杆、爆仓、股力 | `onTick()`、`buy/sellAll`、`liquidate` | 为什么行情用独立随机流？→ 不扰动主随机，模拟器校准不变 |
| `include/time/TimeSystem.h` | 周/日/行动点 | `spendAction/startNextWeek` | 1 行动点 = 1 天；周日结算 |
| `include/story/NpcSystem.h` | 3 个 NPC 好感（0~100） | `addAffinity` | 门槛 30/60/80 解锁渠道 |
| `include/story/StoryFlags.h` | 剧情 flag 集合 | `has/set` | "not:failed" 的取反在哪实现？→ `HasFlag::test` |

### 3.4 事件、结局、存档、模拟器

| 文件 | 职责 | 先看哪里 | 新手疑问 |
| --- | --- | --- | --- |
| `include/events/GameEvent.h` + `.cpp` | 事件基类 + 随机/固定/NPC 三种子类 | `canTrigger()`、`FixedEvent::canTrigger` | 一次性事件怎么记？→ flag `evt_done_<id>` |
| `include/events/Condition.h` + `.cpp` | 9 种触发条件 + 工厂 | `ConditionFactory::create` | 条件为什么能同时给结局用？→ 都接受 `GameContext` |
| `include/events/Effect.h` + `.cpp` | 8 种效果 + `IfEffect`（组合）+ 工厂 | `EffectFactory::create` | `estimateMoneyDelta` 干嘛？→ 模拟器 Bot 估收益 |
| `include/events/EventFactory.h` + `.cpp` | 把 `events.json` 变成对象树 | `buildAll` | 坏数据会怎样？→ 直接抛异常，启动失败 |
| `include/events/EventScheduler.h` + `.cpp` | 权重摇事件、冷却、延迟效果队列 | `rollRandom`、`applyDueEffects` | 冷却为什么 +1？→ 本周结算会先减一次 |
| `include/events/EndingJudge.h` + `.cpp` | 按 priority 找第一个条件全过的结局 | `judge()` | 为什么永远不返回空？→ 必须有 `always` 兜底结局 |
| `include/save/SaveManager.h` + `.cpp` | 3 手动槽 + 自动槽、版本号、原子写 | `save/load/listSlots` | 原子写怎么做？→ 先写 `.tmp` 再 `rename` |
| `include/simulate/SimulationRunner.h` + `.cpp` | headless 跑批 + CSV + 汇总 | `runOne()` 的 while 循环 | 为什么模拟器不用 UI？→ 同一套 `Session/WeekSettlement`，只是前端不同 |
| `include/simulate/BotStrategy.h` + `.cpp` | 3 种 Bot（trader/worker/mixed） | `TraderBot::takeTurn` | `stall` 兜底干嘛？→ Bot 卡住时强制结算 |

### 3.5 界面层（控制台版，你要替换掉的部分）

| 文件 | 职责 | 备注 |
| --- | --- | --- |
| `include/ui/ConsoleUI.h` + `src/ui/ConsoleUI.cpp` | `ConsoleScreen`：`render()` = 清屏 + `draw()` | 子类只管 `draw/handleInput` |
| `include/ui/Screens.h` + `src/ui/Screens.cpp` | 11 个屏幕：标题/校园/移动/市场/背包/炒股/事件/周报/存读档/结局/帮助 | 炒股屏有 K 线绘制 + 鼠标命中（`Screens.cpp` 里的 `drawCandles()`），是 SFML 版最好的参考 |
| `main/main_console.cpp` | 解析 `--data/--seed`，构造 `Game`，捕获启动异常 | 你写 `main_gui.cpp` 时可照抄结构 |

### 3.6 测试

| 文件 | 职责 |
| --- | --- |
| `tests/test_main.cpp` | 11 组、111 项断言：钱包守恒、背包容量/均价、同种子同序列、全市场价差、交易守恒、行动点/结算、存档往返、结局三分支、模拟器不变量、炒股杠杆/爆仓/股力、K 线形态 |

测试是**最好的文档**：想知道某个函数怎么用，先看测试怎么调它。

---

## 4. 跟着代码走三遍

### 4.1 第一遍：从 `main` 到第一屏

```text
main_console.cpp
  → console::init()                        // Windows 控制台 UTF-8 + ANSI
  → 解析 --data / --seed，找不到 data/ 就试 ../data
  → Game game(dataDir, saveDir, seed)      // 构造 ConfigManager（读 6 个 JSON）
  → game.run()
        while (running_) {
            resolveFlow();                 // 栈空 → 压入 TitleScreen
            top->render();                 // 清屏 + draw()
            input = readLine();            // 阻塞读一行
            top->handleInput(input);       // 处理命令
        }
```

按 `1` 之后：

```text
TitleScreen::handleInput("1")
  → Game::newGame()
      → GameContext::initNewGame()
          → wallet += 3000
          → market->onWeekStart()      // 第 1 周趋势
          → market->rollRumor()        // 给第 2 周的情报
          → bus.publish(WeekStartedEvent{1})
      → 把第 1 周固定事件（开学）塞进 pendingDialogs_
  → resolveFlow() 在下一帧把事件弹窗压栈
```

### 4.2 第二遍：买一份二手教材（一次完整交易）

```text
MarketScreen::handleInput("b 1 5")
  → TradeSystem::buy(ctx, "used_book", 5)
      1) 查商品：cfg_.goods(id)         → 不存在 → UnknownGoods
      2) 查地点：该地点在 soldAt 里吗？   → 不在 → WrongLocation
      3) 报价：market->buyPrice(loc, id)  → mid × (1+spread)，取整
      4) 三个上限：限购 / 背包空格 / 现金 → maxQty = min(三者)
      5) qty > maxQty？→ 拒绝并告诉玩家"最多 X 件"
      6) 成交：
           wallet().spend(total)
           inventory().add(id, qty, 单价, 占格)   // 内部更新加权均价
           market->consumeQuota(...)
           bus.publish(TradeCompletedEvent{...})
               → Player::onTradeCompleted 记一条流水
  → 返回 TradeResult{ok=true, msg="买入「二手教材」x5，支出 ￥225"}
  → MarketScreen 把 msg 放进 feedback_，下次 draw() 显示
```

注意：**买卖不消耗行动点**，所以 `Session` 不参与，`TradeSystem` 直接被 UI 调用。这就是"界面只调公开方法"的典型例子。

### 4.3 第三遍：一次周日结算（模板方法）

```text
行动点耗尽 → Game::requestEndWeek()
  → WeekSettlement::run()
        chargeExpenses()        // 扣每周生活费（扣到 0 为止）
        settleStudy()           // 没学习 → 扣分；期中警告；期末挂科/奖学金
        applyScheduledEffects() // 到期延迟效果（室友还钱）
        settleStocks()          // 融资利息 + 股价走一格（可能爆仓）
        settleEnergy()          // 体力回血
        checkMilestones()       // 目前空实现，留给后续扩展
        beginNewWeek()          // week+1、行动点重置、事件冷却递减、广播 WeekStarted
        refreshMarketAndRumors()// 新趋势 + 新情报
  → 自动存档 slot0
  → queueWeeklyReport()          // 周报弹窗
  → 若学期结束 → EndingJudge::judge() → 结局屏
  → 否则 → 把新一周固定事件入队
```

`run()` 里 8 个步骤的顺序是**固定的**，子类只能改某一步的实现，不能改顺序 —— 这就是 `WeekSettlement.h` 里说的模板方法。

### 4.4 第四遍（可选）：存档怎么写进去的

```text
Game::saveGame(1)
  → GameContext::toJson()        // 把 8 个系统各自的 toJson 拼起来
  → data["version"] = 1
  → data["rng"] = rng.toJson()   // 随机状态也存！读档后序列一致
  → data["meta"] = {week, money, location}
  → SaveManager::save(1, data)
       写 slot1.json.tmp → 删除旧 slot1.json → rename
```

读档反过来：`SaveManager::load` 先校验 `version`（<=0 或 >1 都拒绝），再交给 `GameContext::loadFromJson`，各系统 `fromJson` 用 `getOr` 带默认值读，缺字段不崩。

---

## 5. 设计模式在代码里的落点（报告可直接用）

| 模式 | 代码位置 | 一句话解释 |
| --- | --- | --- |
| Observer | `core/EventBus.h`、`Player::onTradeCompleted` | 交易完成 → 广播 → 玩家自动记账，发布方不认识订阅方 |
| Strategy | `IPriceModel` + `buildDefaultPriceChain` | 价格模型可整体替换 |
| Decorator | `PriceDecorator` 的 Season/Trend/Shock/Noise/Clamp | 每层乘一个因子，新增因子不改旧代码 |
| Factory | `EventFactory/EffectFactory/ConditionFactory` | JSON → 对象，内容与机制解耦 |
| Command | `ICommand` + `MoveCommand` 等 | 行动是对象，可记录/回放 |
| Template Method | `WeekSettlement::run()` | 流程固定，步骤可重写 |
| State | `ScreenManager` 栈 + 每个 `IScreen` | 栈顶决定当前状态 |

---

## 6. "我想改 X，该动哪里"速查

| 想做的事 | 动哪里 | 备注 |
| --- | --- | --- |
| 改数值（生活费、目标、体力…） | `data/balance.json` | 不用重编译 |
| 加商品 | `data/goods.json` | 记得写 `soldAt/locFactor/peakWeeks`，`ConfigManager` 会校验 |
| 加地点 | `data/locations.json` + `balance.json` 的 `jobs` | 引用完整性会被校验 |
| 加事件 | `data/events.json` | 18 个事件（5 固定 + 10 随机 + 3 NPC），照着写即可 |
| 加结局 | `data/endings.json` | 必须保留一个 `priority: 99` 的 `always` 兜底 |
| 加一种新行动 | `include/actions/Commands.h` + `src/actions/Commands.cpp` | 实现 `execute()`，返回 `ActionResult` |
| 加一种新条件/效果 | `Condition.h/.cpp` 或 `Effect.h/.cpp` + 对应 Factory | 记得在 Factory 里注册，否则 JSON 里写了会抛异常 |
| 加一层价格因子 | 继承 `PriceDecorator`，在 `buildDefaultPriceChain` 里插进去 | 单测可以直接测 `factor()` |
| 换界面 | 重写 `ui/`（或用 SFML 另起一套） | **不要改逻辑层**，见第二篇文档 |
| 改 UI 显示的数字 | 用 `GoalTracker::snapshot()`，别自己算 | 否则和结局判定漂移 |

---

## 7. 新手最容易踩的 8 个坑

1. **中文乱码（编译期）**：源码是 UTF-8 无 BOM，MSVC 必须加 `/utf-8`。`CMakeLists.txt` 里已经对所有目标加了；如果你新开项目却忘了加，会看到 `C2001: 常量中有换行符` / `C4819`。
2. **中文乱码（运行期）**：SFML 的 `sf::String(std::string)` 按本地编码（GBK）解释，源码里的中文是 UTF-8 → 必须用 `sf::String::fromUtf8`。控制台版则靠 `console::init()` 设 UTF-8 代码页。
3. **前向声明 + `unique_ptr` 成员**：析构函数必须写在 `.cpp` 里（`Game::~Game() = default;`），否则报"不完整类型"。
4. **在 `handleInput` 里 `delete this`**：`ScreenManager` 用 graveyard 延迟销毁，`pop()` 只是把 unique_ptr 移到回收站，下一次 `push/flushGraveyard` 才真正释放。你写 SFML 版时如果也做"屏幕自己关自己"，要照抄这个思路。
5. **事件订阅不取消**：`GameContext` 析构时必须 `bus.unsubscribe(id)`，否则 `Player` 死了，EventBus 里还留着捕获它的 lambda → 悬垂指针。
6. **`const` 对象上调用非 const 方法**：`snapshot(const GameContext&)` 只能读，想改就走非 const 引用。
7. **改 JSON 后没重启进程**：配置只在启动时加载一次；测试也别指望热更新。
8. **`data/` 路径**：程序默认找 `data/`，找不到会试 `../data/`；从别的目录启动就显式 `--data`。

---

## 8. 小练习（做完再去看第二篇）

1. **找数字**：在 `data/balance.json` 里把 `weeklyExpense` 改成 `100`，跑 `huangpu_tests.exe`，观察哪些断言结果变化（提示：周结算相关的断言）。
2. **跟一次事件**：在 `data/events.json` 找到 `borrow`（室友借钱），说清楚它为什么 3 周后会有 600 元回来（提示：`ScheduledEffect` + `EventScheduler::scheduled_`）。
3. **看懂一次拒绝**：构造"背包满"再买大件（自行车占 4 格），从 `TradeSystem::buy` 的哪一行返回 `NotEnoughSlot`？
4. **画一张图**：把 `Player`、`Wallet`、`Inventory`、`EnergySystem`、`StudySystem` 的组合关系画出来，并标出哪些方法会改变状态。
5. **读一个测试**：`tests/test_main.cpp` 里"存档往返"那段，解释为什么 `ctx2.npcs->affinity("roommate") == 25` 能证明存档正确。

<details>
<summary>参考答案要点（先自己做）</summary>

1. `weeklyExpense` 变小 → 每周少扣钱 → 期末总资产变高，`steady`/`partner` 结局比例上升；测试里"周支出已扣除"的断言阈值会变。
2. `ScheduledEffect` 把 `{week: now+3, effect: {type: money, amount: 600}}` 塞进 `EventScheduler::scheduled_`；`WeekSettlement::applyScheduledEffects()` 每周调用 `applyDueEffects()`，到期那周执行并移除。
3. 在 `const int fit = ctx.player->inventory().freeSlots() / g->slots;` 之后，`maxQty <= 0` 且 `fit <= 0` 的分支返回 `NotEnoughSlot`。
4. 组合图见第 2.7 节；会改状态的：`wallet().add/spend/charge`、`inventory().add/remove`、`energy().add/spend`、`study().study/setScore`。
5. 因为好感在 `NpcSystem::toJson` 里被写入 `{"affinity": {...}}`，读档时 `fromJson` 按 key 恢复；25 是测试里手动 `addAffinity("roommate", 25)` 的结果，能对上就说明整条链路（GameContext → NpcSystem）都存/读成功。
</details>

---

## 9. 术语小词典

| 术语 | 在这份代码里的意思 |
| --- | --- |
| 组合根（Composition Root） | `GameContext`：所有对象在这里被创建、接线 |
| 依赖注入 | 构造 `GameContext` 时传入 `config/rng/bus` 的引用，而不是在内部 new 单例 |
| 前向声明 | `class Player;` 只告诉编译器"有这个名字"，不暴露定义 |
| 冻结接口 | W1 定下、全组同意才改的 8 个 `I*.h` |
| 垂直切片 | 一条完整可玩的窄流程（标题→买卖→结算→结局） |
| fail fast | 数据错了就启动时崩，别带病运行 |
| headless | 不开窗口、直接跑逻辑（模拟器） |
| 只读快照 | `GoalSnapshot`：给 UI 看的当期数值，不持有引用、不回写 |

---

## 10. 下一步

- 想动界面 → 打开同目录的 `SFML图形界面教程.md`，那里有可直接编译的完整样例（`gui/` 目录，已在本机用 MSVC + SFML 3.1.0 编译运行通过；打包好的 exe 在 `dist/gui-demo-win64/`）。
- 想动玩法 → 从第 6 节速查表挑一行，改完跑 `huangpu_tests.exe`。
- 想写报告 → 第 5 节的设计模式表 + `docs/架构说明.md` 的类图。
