// 功能导读  先看公共条件，再看派生类增加的门槛。实际选择哪一项要去 Session::applyChoice 查下标。
// 跨文件追踪  F14。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/events/GameEvent.h
//
// D01  昀  区分事件、条件和效果
// 事件保存可选回答，条件负责判断能否发生，效果负责实际改动。固定、随机和人物事件共用基础检查。
// 自测  给已答过的一次性故事再做检查，确认不会重播。
#include "events/GameEvent.h"

#include "core/GameContext.h"
#include "core/IEffect.h"
#include "core/Session.h"
#include "events/Condition.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"

bool GameEvent::canTrigger(const GameContext& ctx) const {
    // 如果只能发生一次，而且已经发生过，就交回否。
    if (once && ctx.flags->hasAnswered(id)) return false;
    for (const auto& c : conditions)
        // 再检查每一个条件。只要有一项没通过就停下。
        if (!c->test(ctx)) return false;
    // 走到这里，才说明检查全部通过。
    return true;
}

void GameEvent::apply(GameContext& ctx) const {
    // 默认选第一项也走相同的完成检查和冷却登记。
    Session::applyChoice(ctx, *this, 0);
}

bool FixedEvent::canTrigger(const GameContext& ctx) const {
    if (ctx.time->week() != week) return false;
    return GameEvent::canTrigger(ctx);
}

bool NpcEvent::canTrigger(const GameContext& ctx) const {
    // atLeast 表示“至少”。陈默需要 40 点，39 不够，40 刚好。
    // F14.05  人物事件先检查最低好感，再复用基类对一次性标记和其他条件的检查。
    if (!ctx.npcs->atLeast(npcId, minAffinity)) return false;
    // 再请父类检查共同的要求。例如，这件事是否已经答过、当前地点是否正确。
    return GameEvent::canTrigger(ctx);
}
