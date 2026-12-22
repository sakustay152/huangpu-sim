// 功能导读  同一个 takeTurn 接口由不同策略实现。找到它们共同使用的 runCommand，就能跟回玩家也会用到的行动流程。
// 配套文件  src/simulate/BotStrategy.cpp
//
// A13  林  让模拟器重复执行同样的行动
// 不同策略从同一份对局读取可选行动。卖空物品可能改变背包列表，因此先复制待处理清单，再逐件成交。
// 自测  假设有两种物品，卖完第一种后检查第二种是否仍被处理。
#pragma once
// ============================================================
// [simulate/BotStrategy] headless 策略（组长 A；与 B/C 商定的接口）
// 分工 7.2：SimulationRunner 用策略接口跑批，与游戏共用同一套规则
// （同一 GameContext/Session/TradeSystem），保证"模拟即游戏"。
// IChoiceResolver：Bot 如何选事件选项（用 IEffect::estimateMoneyDelta 估收益）。
// ============================================================
#include <memory>
#include <string>

class GameContext;
class GameEvent;

class IChoiceResolver {
public:
    virtual ~IChoiceResolver() = default;
    // 这里约定要交回一个整数，代表选中哪一项。
    virtual int chooseChoice(const GameEvent& ev, const GameContext& ctx) const = 0;
};

class BotStrategy {
public:
    virtual ~BotStrategy() = default;
    virtual std::string name() const = 0;

    // true 表示经 Session 完成了耗时命令。直接买卖返回 false，但成交仍会扣小时。
    // 模拟循环用连续的 false 次数判断是否需要强制休息。
    virtual bool takeTurn(GameContext& ctx) = 0;
};

// 工厂：trader / worker / mixed；未知名字抛异常
std::unique_ptr<BotStrategy> makeStrategy(const std::string& name);

// 模拟器默认的事件选项解析器（估算现金收益最大的选项）
const IChoiceResolver& defaultResolver();
