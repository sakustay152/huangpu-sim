#include "core/Session.h"

#include "core/DomainEvents.h"
#include "core/EventBus.h"
#include "core/GameContext.h"
#include "core/IEffect.h"
#include "events/GameEvent.h"
#include "events/EventScheduler.h"
#include "stock/StockSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"

namespace {
void finishTimedAction(GameContext& ctx, const ICommand& cmd, ActionOutcome& out, int oldWeek, int oldDay) {
    ctx.stock->onTick(ctx);
    ctx.bus.publish(ActionTakenEvent{cmd.name()});

    std::string notice;
    ctx.handleFaintAndAdvance(notice);
    out.fainted = !notice.empty();
    out.result.msg += notice;

    out.weekAdvanced = ctx.time->week() != oldWeek;
    const bool newDay = out.weekAdvanced || ctx.time->day() != oldDay;
    if (newDay && !out.fainted) ctx.handleNewDay();
}
}

ActionOutcome Session::runAction(GameContext& ctx, const ICommand& cmd) {
    if (ctx.hasEnded()) return {ActionResult::rejected("这一局已经结束。")};
    if (!ctx.time->canAct())
        return {ActionResult::rejected("凌晨 2 点的困意压垮了你……（昏迷边缘，先睡觉）")};

    const int weekBefore = ctx.time->week();
    const int dayBefore = ctx.time->day();

    ActionOutcome out;
    out.result = cmd.execute(ctx);
    if (!out.result.ok || !out.result.consumedTime) return out;

    finishTimedAction(ctx, cmd, out, weekBefore, dayBefore);
    if (out.weekAdvanced || out.fainted || ctx.hasEnded()) return out;
    out.event = ctx.events->afterAction(ctx, out.result.socialNpc);
    return out;
}

std::string Session::applyChoice(GameContext& ctx, const GameEvent& ev, int choiceIdx) {
    if (ev.choices.empty()) return "";
    if (ev.once && ctx.flags->hasAnswered(ev.id)) return "这件事已经有了结果。";
    if (choiceIdx < 0 || choiceIdx >= static_cast<int>(ev.choices.size())) return "请重新选择。";
    const auto& choice = ev.choices[static_cast<std::size_t>(choiceIdx)];

    std::string out = "你选择了：" + choice.text;
    if (!choice.reply.empty()) out += "\n" + choice.reply;
    for (const auto& effect : choice.effects) {
        std::string msg = effect->apply(ctx);
        if (!msg.empty()) out += "\n  · " + msg;
    }
    ctx.flags->markAnswered(ev.id);
    ctx.events->markTriggered(ev);
    return out;
}
