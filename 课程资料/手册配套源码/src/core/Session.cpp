// A07  林  区分操作成功和时间前进
// 先执行一次命令。失败或不耗时就提前返回，成功且耗时才处理时间和后续事件。作答另有防重检查。
// 自测  对比喝咖啡、买书和余额不足三种情况，逐一核对时钟。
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
// 只处理已经花过时间的行动。命令本身已扣过小时，这里不能再扣一次。
void finishTimedAction(GameContext& ctx, const ICommand& cmd, ActionOutcome& out, int oldWeek, int oldDay) {
    ctx.stock->onTick(ctx);
    ctx.bus.publish(ActionTakenEvent{cmd.name()});

    std::string notice;
    ctx.handleFaintAndAdvance(notice);
    out.fainted = !notice.empty();
    out.result.msg += notice;

    out.weekAdvanced = ctx.time->week() != oldWeek;
    const bool newDay = out.weekAdvanced || ctx.time->day() != oldDay;
    // 昏迷时校医院已经刷新过新的一天。正常睡醒才需要在这里刷新。
    if (newDay && !out.fainted) ctx.handleNewDay();
}
} // namespace

ActionOutcome Session::runAction(GameContext& ctx, const ICommand& cmd) {
    // 第一步：只判断现在能不能行动。还没有扣钱或扣体力。
    if (ctx.hasEnded()) return {ActionResult::rejected("这一局已经结束。")};
    if (!ctx.time->canAct())
        return {ActionResult::rejected("凌晨 2 点的困意压垮了你……（昏迷边缘，先睡觉）")};

    const int weekBefore = ctx.time->week();
    const int dayBefore = ctx.time->day();

    // 第二步：只执行一次。买不起书会失败，喝咖啡会成功，两者都停在这里。
    ActionOutcome out;
    out.result = cmd.execute(ctx);
    if (!out.result.ok || !out.result.consumedTime) return out;

    // 第三步：处理耗时行动的后续变化。跨周先交给周报，不能插入新的随机选择。
    finishTimedAction(ctx, cmd, out, weekBefore, dayBefore);
    if (out.weekAdvanced || out.fainted || ctx.hasEnded()) return out;
    out.event = ctx.events->afterAction(ctx, out.result.socialNpc);
    return out;
}

std::string Session::applyChoice(GameContext& ctx, const GameEvent& ev, int choiceIdx) {
    if (ev.choices.empty()) return "";
    // 同一段一次性故事已经答过，就在这里停下。
    if (ev.once && ctx.flags->hasAnswered(ev.id)) return "这件事已经有了结果。";
    // 选项编号超出了范围，请玩家重新选择。
    if (choiceIdx < 0 || choiceIdx >= static_cast<int>(ev.choices.size())) return "请重新选择。";
    const auto& choice = ev.choices[static_cast<std::size_t>(choiceIdx)];

    std::string out = "你选择了：" + choice.text;
    if (!choice.reply.empty()) out += "\n" + choice.reply;
    for (const auto& effect : choice.effects) {
        // 把玩家选中那一句下面的效果逐个执行。例如帮忙会记下折扣。
        std::string msg = effect->apply(ctx);
        if (!msg.empty()) out += "\n  · " + msg;
    }
    // 把“已经答过”记下来。即使婉拒，也会执行这一行。
    ctx.flags->markAnswered(ev.id);
    ctx.events->markTriggered(ev);       // 随机事件冷却登记
    return out;
}
