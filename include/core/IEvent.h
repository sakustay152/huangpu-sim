// 功能导读  先区分询问是否可触发与实际应用事件。再看 GameEvent 的公共判断和人物事件增加的好感要求。
//
// D01  昀  区分事件、条件和效果
// 事件保存可选回答，条件负责判断能否发生，效果负责实际改动。固定、随机和人物事件共用基础检查。
// 自测  给已答过的一次性故事再做检查，确认不会重播。
#pragma once
// ============================================================
// [core/IEvent] 事件接口（组长 A 维护，W1 冻结接口；D 实现）
// 分工 7.5：IEvent { canTrigger(ctx); apply(ctx); }
// GameEvent 抽象基类实现本接口，RandomEvent/FixedEvent/NpcEvent 继承。
// ============================================================
#include <string>

class GameContext;

class IEvent {
public:
    virtual ~IEvent() = default;

    // 当前上下文是否允许触发（周数/地点/flag/好感/资产等条件）
    // canTrigger 的意思是“现在可以发生吗”。这里只约定问题，答案由具体事件给出。
    virtual bool canTrigger(const GameContext& ctx) const = 0;

    // 触发事件（默认取第一个选项；带选项的事件走 Session::applyChoice）
    virtual void apply(GameContext& ctx) const = 0;
};
