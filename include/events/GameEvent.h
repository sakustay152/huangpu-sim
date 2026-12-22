// 功能导读  先看公共条件，再看派生类增加的门槛。实际选择哪一项要去 Session::applyChoice 查下标。
// 配套文件  src/events/GameEvent.cpp
//
// D01  昀  区分事件、条件和效果
// 事件保存可选回答，条件负责判断能否发生，效果负责实际改动。固定、随机和人物事件共用基础检查。
// 自测  给已答过的一次性故事再做检查，确认不会重播。
#pragma once
// ============================================================
// [events/GameEvent] 事件继承体系（昀 · 事件与剧情）
// 继承树（分工 9）：
//   IEvent（冻结接口）
//     └─ GameEvent（公共基类：条件 + 选项 + 效果）
//          ├─ RandomEvent（带权重/冷却，进随机池）
//          ├─ FixedEvent（固定周触发：开学/期中/双十一/期末）
//          └─ NpcEvent（好感门槛触发的 NPC 小线）
// 多态落点：canTrigger/apply/weight 虚函数。
// ============================================================
#include <memory>
#include <string>
#include <vector>

#include "core/IEvent.h"

class GameContext;
class ICondition;
class IEffect;

class GameEvent : public IEvent {
public:
    struct Choice {
        std::string text;
        std::vector<std::unique_ptr<IEffect>> effects;
        std::string reply; // 选完后的回应，拒绝时也可以有下文
    };

    std::string id, name, text;
    std::vector<Choice> choices;
    std::vector<std::unique_ptr<ICondition>> conditions;
    // once 表示事件是不是只能发生一次。默认值 false 表示没有这项限制。
    bool once = false; // 一次性事件（触发过就不再触发）

    bool canTrigger(const GameContext& ctx) const override;
    void apply(GameContext& ctx) const override; // 默认取第一个选项（headless 兜底）

    virtual int weight(const GameContext& ctx) const { (void)ctx; return 1; }
};

class RandomEvent : public GameEvent {
public:
    int weightValue = 10;      // 触发权重
    int cooldownWeeks = 2;     // 冷却（周）
    int weight(const GameContext& ctx) const override { (void)ctx; return weightValue; }
};

class FixedEvent : public GameEvent {
public:
    int week = 1; // 触发周
    bool canTrigger(const GameContext& ctx) const override;
};

class NpcEvent : public GameEvent {
public:
    std::string npcId;
    int minAffinity = 0;
    int firstWeek = 1, lastWeek = 18; // 从 weekBetween 读取，供社交页显示。
    bool canTrigger(const GameContext& ctx) const override;
};
