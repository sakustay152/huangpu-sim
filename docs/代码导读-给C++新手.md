# 《校园浮生录》给 C++ 新手的代码导读

## 先动手，再看函数

在编译好的练习目录双击 `learn.bat`。按自己的英文字母。先猜结果，看到屏幕上的五项数值后，选一项解释它为什么发生变化。判断题中的 1 表示是，0 表示否。

打开 [五人练习导读](五人练习导读.md)，每一题都有实验入口、规则入口和一个可以反过来问的问题。下面的行号对应详注版。使用无注释版时，可在分角色源码手册里切换到同一条语句。

## 先读一张咖啡券的去向

打开分角色源码手册，点“跟着咖啡券读 8 步”。答辩演示版读取 3 号档，按 5 找陈默，再按 4 送礼。教学方案第 32 页可以和这段代码一起读。

**先猜一下。** 在图书馆，背包里只有 1 张咖啡券。送礼要 3 点体力。现在只有 2 点体力，按 4 之后，背包里会剩几张？

| 先读的文件和行号 | 在代码里找 | 用一句话解释 |
| --- | --- | --- |
| [SocialMenu.cpp 第 24 行](../src/ui/SocialMenu.cpp#L24) | `find` | 先看看背包里有没有他喜欢的礼物。此时只查数量。 |
| [SocialMenu.cpp 第 33 行](../src/ui/SocialMenu.cpp#L33) | `make_unique<GiftCommand>` | 创建一条送礼命令，咖啡券还在背包里。 |
| [main_gui.cpp 第 1635 行](../main/main_gui.cpp#L1635) | `performAction` | 窗口把刚才那条命令交给游戏。 |
| [Session.cpp 第 45 行](../src/core/Session.cpp#L45) | `cmd.execute(ctx)` | 按命令的实际类型执行。这里执行送礼。 |
| [Commands.cpp 第 260 行](../src/actions/Commands.cpp#L260) | `spend(3)` | 先试着花 3 点体力。体力不够就返回，后面不再执行。 |
| [Commands.cpp 第 265 行](../src/actions/Commands.cpp#L265) | `remove` | 通过检查才从背包移走 1 张咖啡券。 |
| [Commands.cpp 第 268 行](../src/actions/Commands.cpp#L268) | `addAffinity` | 按礼物配置更新好感。陈默从 32 升到 40。 |
| [events.json 第 389 行](../data/events.json#L389) | `senior_notes` | 答应搬讲义才写入折扣资格。 |

**核对答案。** 体力只有 2 点，命令提前结束，咖啡券还剩 1 张。把体力改成 10 点再读一次。执行成功后剩 0 张。回答邀请之前，考研资料的进货价仍是 42 元。

### 看懂三个常用符号

- `menu.gift` 中的点表示取菜单里的一个成员。这里取出这位同学喜欢的礼物资料。
- `npc->id` 表示沿着指针找到这位同学，再读他的编号。看 [SocialMenu.cpp 第 31 行](../src/ui/SocialMenu.cpp#L31)，先检查是否有这个人。
- `choices[number - 1]` 中的方括号表示按位置查找。屏幕上排第 1 的选项放在数组的第 0 格。

### 一个菜单，两种输入

在 [主窗口第 1630 行](../main/main_gui.cpp#L1630) 观察收到的选项编号。先点击按钮，再读同一份档按 4，比较两次收到的编号。

## 先读一次买书，读懂就可以停下

用分角色源码手册，点右上方的“完整源码”，搜索下面的函数名。想一次只读一行，点“试一试”，展开“按名字选一道练习”。

**先猜一下。** 你有 3,000 元，背包是空的。早上 8 点在宿舍买 1 本 40 元的教材。店里有 24 本，每天限购 8 本。买完后，钱、背包、货架、限购和时间会变成多少？这些数字来自手册里的“课堂实验”，随机种子是 193，跳过了开场事件。

| 要找的答案 | 去哪里读 | 用自己的话说 |
| --- | --- | --- |
| 谁收到输入？ | 天的 E06，搜索 `marketTrade` | 按钮参数给出行号、方向和数量。窗口构造一条市场命令。 |
| 谁执行命令？ | 林的 A07，[Session.cpp 第 45 行](../src/core/Session.cpp#L45) | `cmd` 是这次的命令。`execute(ctx)` 让命令对当前游戏做事。返回结果交给 `out.result`。 |
| 还可以买几本？ | 铁的 B06，[Market.cpp 第 221 行](../src/economy/Market.cpp#L221)、[第 229 行](../src/economy/Market.cpp#L229) | 市场先取库存与限购的较小值。交易获准后才各减一本，剩 23 本和 7 个名额。 |
| 谁真的改了钱？ | 玺的 C06，[TradeSystem.cpp 第 113 行](../src/player/TradeSystem.cpp#L113)、[第 116 行](../src/player/TradeSystem.cpp#L116) | 钱包扣 40 元，剩 2,960 元。背包增加 1 本。记流水时不会再扣款。 |
| 时钟和剧情呢？ | 林的 A07，[Session.cpp 第 46 行](../src/core/Session.cpp#L46)、[第 51 行](../src/core/Session.cpp#L51)，昀的 D05 | 成交时已走到 9 点。耗时行动更新行情。买书没有返回人物编号，之后才有机会遇到随机事件。 |

**换一个数字。** 同一天再买 8 本。货架上的 23 本够卖，但只剩 7 个名额。游戏拒绝整笔请求。上面五个数字都保持不变。请用手指指出 `Session.cpp` 中让程序提前返回的那一行。

<details><summary>我猜好了，看看答案</summary>

看 [Session.cpp 第 46 行](../src/core/Session.cpp#L46)。`!` 表示“没有”，`||` 表示“或者”。交易失败时，第一项成立。喝咖啡成功但没有耗时，第二项成立。两种情况都会在这一行返回，后面的行情和事件不会再更新。

</details>

## 0. 先在纸上画四个箭头

玩家点按钮 → 菜单生成命令 → 对局执行命令 → 窗口展示结果。

画面只读数据，收到操作才提交请求。想复现同一次行动，先运行 `learn.bat`。在[五人练习](五人练习导读.md)中找到自己，再跟着页内行号读。

## 1. 10 分钟把它跑起来

### 1.1 两条构建路线

| 路线 | 命令 | 适用 |
| --- | --- | --- |
| MSVC 直编（快） | `build.bat` | 只有 Visual Studio、不想碰 CMake |
| CMake | `build-vs.bat` | 已安装 CMake，希望用 Visual Studio 打开解决方案 |

运行 `build.bat` 后到 `build` 找程序。运行 `build-vs.bat` 后到 `build-vs/Release` 找程序。下面每行都可以在相应目录中单独执行。

```bat
huangpu_gui.exe
huangpu_learn.exe E
huangpu_simulate.exe --seed 42 --simulate 1 --strategy all --out sample.csv
huangpu_learn.exe all
huangpu_tests.exe
huangpu_economy_tests.exe
huangpu_social_tests.exe
```

### 1.2 运行参数

```bat
huangpu_gui.exe --seed 42
huangpu_gui.exe --selftest
huangpu_simulate.exe --simulate 200 --seed 42 --strategy all --out sim_result.csv
huangpu_tests.exe
```

> 注意：`build.bat` 里写死的 `VSDIR` 可能和你机器上的 Visual Studio 安装路径不同，第一次跑如果报“找不到 vcvars64.bat”，改那个变量即可。

### 1.3 目录地图（先记住这 6 行）

```text
校园浮生录-v1.3.0-源码/
├── include/   ← 49 个头文件：所有类的"说明书"（声明）
├── src/       ← 36 个源文件：所有类的"实现"（定义）
├── main/      ← 窗口、音频、图表与模拟器
├── tests/     ← 核心、经济、社交、五人分工练习共 4 组
├── data/      ← 11 个 JSON：数值、商品、地点、事件、NPC、结局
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

### 2.2 声明和定义

打开 [GuiAudio.h](../main/GuiAudio.h)。`void setMuted(bool muted)` 说的是这个函数接收一个真假值。再看 [GuiAudio.cpp](../main/GuiAudio.cpp)，找到同名函数，看它怎样暂停或恢复设备。头文件告诉使用者能请求什么，实现文件负责做完那件事。

### 2.3 引用 `&`、`const`、值传递

```cpp
// 参数用 const 引用：不拷贝，且承诺"我不改你"
Market(const ConfigManager& cfg, Random& rng);   // rng 不是 const：Market 要摇随机数
```

- `const ConfigManager&`：只读，且避免拷贝整个配置对象。
- `Random&`：要改它内部状态（推进随机序列），所以不能 const。
- 返回 `const std::vector<Listing>&`：把内部容器借给你看，不拷贝；你也别想改它。

项目里几乎所有"传对象"都用引用，只有小类型（int/double/enum）用值。

### 2.4 指针与所有权

在 [SocialMenu.cpp 第 33 行](../src/ui/SocialMenu.cpp#L33) 停下，注意 `make_unique`。它创建一条命令，交给一个独占指针管理。没有合适的命令就返回空指针。窗口先检查是否为空，有命令时才用 `std::move` 交给执行函数。转交对象所有权和从背包移除一张券分属两个动作。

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

### 2.6 继承、虚函数和多态

先看 [ICommand.h](../include/core/ICommand.h)，再看 [Commands.h](../include/actions/Commands.h)。送礼和学习的实现都承诺提供 `execute`。对局在 [第 45 行](../src/core/Session.cpp#L45) 使用相同的写法，实际动作取决于本次传入的是哪一个对象。

**试一试。** 把送礼换成学习，谁负责判断体力够不够？在对应命令的实现里找到检查。再看 `Session`，它只关心结果是否成功、是否耗时。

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
| `include/util/StringUtils.h` | 文字和数字解析 | `parseInt` | 为什么拒绝 2abc？ |

| `include/core/ConfigDefs.h` | 5 个配置结构体（`BalanceDef/GoodsDef/LocationDef/NpcDef/EndingDef`） | `BalanceDef` 字段 | 所有数值默认值都在这，和 `data/balance.json` 对应 |
| `include/core/ConfigManager.h` | 启动时读 11 个 JSON + 交叉校验 | 构造函数末尾的校验块 | 为什么启动就崩？→ 数据引用错了，`fail()` 抛异常 |
| `include/core/Random.h` | splitmix64 可复现随机；状态可存档 | `next()` | 为什么不用 `std::rand`？→ 不可复现、不可序列化 |
| `include/core/ISaveable.h` | `toJson()/fromJson()` 接口 | 两行 | 所有进存档的系统都实现它 |
| `include/core/EventBus.h` | 类型安全的发布/订阅（Observer） | `subscribe/publish/unsubscribe` | 为什么 `publish` 要先拷贝一份订阅者？→ 允许回调里再订阅/退订 |
| `include/core/DomainEvents.h` | 4 种事件载荷 | 4 个 struct | `TradeCompleted` 谁发谁收？→ `TradeSystem` 发，`Player` 记账 |

### 3.2 核心骨架（一定要读透）

| 文件 | 职责 | 先看哪里 | 新手疑问 |
| --- | --- | --- | --- |
| `include/core/GameContext.h` + `src/core/GameContext.cpp` | **组合根**：8 个系统的组装、事件接线、存档聚合 | 构造函数里的 8 个 `make_unique`、`wireSubscriptions`、`toJson/loadFromJson` | 为什么用依赖注入不用单例？→ 可测试、可多实例（模拟器每局一个） |
| [主窗口](../main/main_gui.cpp) | 启动、换页和显示 | `WinMain`、`drawApp` | 怎样区分重绘和提交？ |

| `include/core/Session.h` + `src/core/Session.cpp` | **一次行动**的完整管道（游戏与模拟器共用） | `runAction()` | 命令成功且耗时才更新股价。先查人物支线，再尝试随机事件 |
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
| `include/time/TimeSystem.h` | 周、星期与小时 | `spendHours/advanceDay` | 看时钟和跨周标志怎样改变 |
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
| `include/save/SaveManager.h` + `.cpp` | 5 个手动槽和 1 个自动槽、版本号、原子写 | `save/load/listSlots` | 原子写怎么做？→ 先写 `.tmp` 再 `rename` |
| `include/simulate/SimulationRunner.h` + `.cpp` | headless 跑批 + CSV + 汇总 | `runOne()` 的 while 循环 | 为什么模拟器不用 UI？→ 同一套 `Session/WeekSettlement`，只是前端不同 |
| `include/simulate/BotStrategy.h` + `.cpp` | 3 种 Bot（trader/worker/mixed） | `TraderBot::takeTurn` | `stall` 兜底干嘛？→ 连续 9 次返回 false 时推进一天并回宿舍 |

## 3.5 主窗口和页面

看[天的 12 个单元](组员E交付说明-图形界面.md)。先用 E09 和 E06 说清收到了什么请求，再查 E02 的输入坐标与按键。绘图底层放在手册的选读附录里。

### 3.6 测试

| 文件 | 职责 |
| --- | --- |
| `tests/test_main.cpp` | 170 项断言：钱包守恒、背包容量/均价、同种子同序列、全市场价差、交易守恒、时间与结算、存档往返、结局判定（新增学业结局另见 social_tests.cpp）、模拟器不变量、炒股杠杆/爆仓/股力、K 线形态 |

测试是**最好的文档**：想知道某个函数怎么用，先看测试怎么调它。

---

## 4. 跟着代码走三遍

### 4.1 第一遍，从窗口入口到第一屏

[WinMain](../main/main_gui.cpp#L2193) 读取参数，建立对局管理对象。传入 `--selftest` 时走自动验证。正常启动时准备字体和内存画布、读地点图与音乐、显示标题，再等待鼠标或按键消息。找 `drawApp`，指出最先画出的页面由什么决定。

### 4.2 第二遍，分清读输入和做买卖

打开 [Commands.cpp 第 59 行](../src/actions/Commands.cpp#L59)。输入 `b 2 max`，b 表示买，2 指商品表的第二行，max 表示尽量多买。`MarketTradeCommand::fromInput` 只解析文字并创建命令。[第 83 行](../src/actions/Commands.cpp#L83) 减 1，是因为商品表的第一项放在数组下标 0。等到执行时，[requestedQuantity](../src/actions/Commands.cpp#L86) 才根据最新的库存、限购、现金与背包计算数量。

| 输入 | 读输入时 | 执行时 |
| --- | --- | --- |
| `b 2` | 记下默认数量 1 | 尝试买 1 件 |
| `b 2 0` | 提示数量错误 | 没有命令，不会执行 |
| `b 2 max` | 暂不指定件数 | 查询此刻能买多少。若连一件也买不了，检查一件以取得具体失败原因 |
| `s 2 max` | 暂不指定件数 | 按背包里实际持有的数量卖出 |

成交时 `TradeSystem` 扣掉游戏时间。`Session` 只根据返回值决定后续处理，不再扣一次。股票买卖走 `StockSystem`，消耗体力。两者可以分别试一次，对比时钟。

### 4.3 第三遍，为什么换周后才结算上周？

周日入睡，`TimeSystem::advanceDay` 把日期推进到下周一。`Session` 把 `weekAdvanced` 设为真。界面收到这个结果后发起结算。`WeekSettlement::run` 通过 `settledWeek()` 找刚结束的那一周。

按 `src/core/WeekSettlement.cpp` 中的顺序读。先扣生活费、算学业、执行到期效果，再处理股票和体力、检查重要节点。只有游戏还没结束，才进入新一周并刷新行情和消息。想一想，如果绘制一次周报就执行一次结算，重复调整窗口大小会怎样？

### 4.4 选读，为什么不直接覆盖当前局？

打开 `src/save/SaveManager.cpp`。0 号是自动档，1 到 5 号是手动档。读入时先在另一个 `GameContext` 中恢复各对象和随机状态，成功后再交给界面。读失败时，当前游戏仍可继续。

### 4.5 选读，让电脑替你玩

在 `src/simulate/BotStrategy.cpp` 找三个 `takeTurn`。它们都回答“这一步干什么”。先读最短的 `WorkerBot`，再读 `TraderBot` 和 `MixedBot`。

- `actAt` 把路程和目的分开。人在食堂，想去图书馆学习，这一步先走路。
- `saleDestination` 找出哪一摞货值得去卖。`sellOrTravel` 先抄下背包清单。卖空第一摞后，原背包里的第二摞会往前移，清单上的顺序仍然不变。
- `planPurchase` 只制定计划。`buyOrWork` 决定现在出发、进货还是打工。两种策略共用这些函数，保留各自的条件和门槛。
- 直接交易由 `TradeSystem` 扣小时。模拟器里的 `takeTurn` 返回 false 也可能刚刚成交。要判断有没有耗时，应查看交易前后的时钟。连续 9 次返回 false，模拟循环会安排休息。

## 5. 设计模式在代码里的落点（报告可直接用）

| 模式 | 代码位置 | 一句话解释 |
| --- | --- | --- |
| Observer | `core/EventBus.h`、`Player::onTradeCompleted` | 交易完成 → 广播 → 玩家自动记账，发布方不认识订阅方 |
| Strategy | `IPriceModel` + `buildDefaultPriceChain` | 价格模型可整体替换 |
| Decorator | `PriceDecorator` 的 Season/Trend/Shock/Noise/Clamp | 每层乘一个因子，新增因子不改旧代码 |
| Factory | `EventFactory/EffectFactory/ConditionFactory` | JSON → 对象，内容与机制解耦 |
| Command | `ICommand` + `MoveCommand` 等 | 行动是对象，可记录/回放 |
| Template Method | `WeekSettlement::run()` | 流程固定，步骤可重写 |
| 命令 | `SocialMenu::choose` 和 `GiftCommand` | 选择与执行分离 |

---

## 6. "我想改 X，该动哪里"速查

| 想做的事 | 动哪里 | 备注 |
| --- | --- | --- |
| 改数值（生活费、目标、体力…） | `data/balance.json` | 不用重编译 |
| 加商品 | `data/goods.json` | 记得写 `soldAt/locFactor/peakWeeks`，`ConfigManager` 会校验 |
| 加地点 | `data/locations.json` + `balance.json` 的 `jobs` | 引用完整性会被校验 |
| 加事件 | `data/events.json` | 32 个事件（7 固定 + 19 随机 + 6 段人物剧情），照着写即可 |
| 加结局 | `data/endings.json` | 必须保留一个 `priority: 99` 的 `always` 兜底 |
| 加一种新行动 | `include/actions/Commands.h` + `src/actions/Commands.cpp` | 实现 `execute()`，返回 `ActionResult` |
| 加一种新条件/效果 | `Condition.h/.cpp` 或 `Effect.h/.cpp` + 对应 Factory | 记得在 Factory 里注册，否则 JSON 里写了会抛异常 |
| 加一层价格因子 | 继承 `PriceDecorator`，在 `buildDefaultPriceChain` 里插进去 | 单测可以直接测 `factor()` |
| 改页面 | `main/main_gui.cpp` | 找对应的 draw 函数，先检查显示，再查输入。 |
| 改 UI 显示的数字 | 用 `GoalTracker::snapshot()`，别自己算 | 否则和结局判定漂移 |

---

## 7. 新手最容易踩的 8 个坑

1. **中文乱码（编译期）**：源码是 UTF-8 无 BOM，MSVC 必须加 `/utf-8`。`CMakeLists.txt` 里已经对所有目标加了；如果你新开项目却忘了加，会看到 `C2001: 常量中有换行符` / `C4819`。
2. **运行时中文乱码**。源码与构建参数使用 UTF-8，Win32 文字经 `toW` 转换。
3. **不完整类型**。对象生命周期要和实现文件的完整定义对应。只前向声明时，不要直接访问对象成员。
4. **在绘制时修改背包**。绘制会重复执行。把购买和送礼交给命令。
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
3. 在 `const int fit = ctx.player->inventory().freeSlots() / g->slots;` 之后，排除限购问题后，`fit == maxQty` 的分支返回 `NotEnoughSlot`。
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

- 想找一条人物支线，跟着[昀的实测步骤](昀-事件社交与结局.md)操作。
- 想改页面，先看[天的交付说明](组员E交付说明-图形界面.md)。
- 想改规则，在副本上修改。用 `build-vs.bat` 重新构建后运行 `ctest --test-dir build-vs -C Release --output-on-failure`。
- 想写报告，核对[架构说明](架构说明.md)与[逐局记录](sim_result.csv)。

### 按住按钮再松开，为什么有时没有切页？

在 Win32 标题页按住“读取存档”。图案下沉，点击范围保持原位。拖到空白处松开，仍停在标题页。原地松开，读档页用 180 毫秒淡入。试完按 Esc 返回，不用保存。

在 `main/main_gui.cpp` 中，`buttonAt` 根据逻辑坐标找按钮。按下时保存按钮，松手时比较动作、参数和原来的矩形。只有匹配才调用一次 `onButton`。留在当前页时按钮短暂高亮，切页时 `PageMotion` 混合新旧画面。计时器只管显示，动画结束就停。
