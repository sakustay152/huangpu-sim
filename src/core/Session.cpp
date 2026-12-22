// 功能导读  重点看命令的返回值如何决定后续处理。再看 applyChoice 何时记录已回答，何时把具体奖励交给效果对象。
// 跨文件追踪  F01、F04、F15、F19。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/core/Session.h
//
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
    // 换成买书。成交后时钟从 8 点走到 9 点，这一行就给股价添一条记录。
    // F04.06  耗时后的公共处理只调用一次 onTick，接着广播行动名。时钟由具体行动推进，这里无需再扣一小时。
    // F19.01  完成耗时行动后，规则层通知虚拟行情对象更新一次。画面每秒刷多少次不影响这个调用次数。
    ctx.stock->onTick(ctx);
    // 通知关心这次行动的对象。通知里带着行动的名字。
    ctx.bus.publish(ActionTakenEvent{cmd.name()});

    std::string notice;
    ctx.handleFaintAndAdvance(notice);
    // 如果熬到昏迷，校医院会留下提示。fainted 记住这件事是否发生。
    out.fainted = !notice.empty();
    out.result.msg += notice;

    // 把现在的周数和行动前的周数比一比。第 7 周变成第 8 周，就要准备周报。
    out.weekAdvanced = ctx.time->week() != oldWeek;
    const bool newDay = out.weekAdvanced || ctx.time->day() != oldDay;
    // 昏迷时校医院已经刷新过新的一天。正常睡醒才需要在这里刷新。
    // F04.07  昏迷处理里已经刷新过新的一天。这个额外判断能防止同一天重复刷新天气和补货。
    if (newDay && !out.fainted) ctx.handleNewDay();
}
} // namespace

ActionOutcome Session::runAction(GameContext& ctx, const ICommand& cmd) {
    // 第一步：只判断现在能不能行动。还没有扣钱或扣体力。
    // F04.02  先拦住已经结束的对局和不能再行动的时刻。这里返回时命令还没有执行。
    if (ctx.hasEnded()) return {ActionResult::rejected("这一局已经结束。")};
    if (!ctx.time->canAct())
        return {ActionResult::rejected("凌晨 2 点的困意压垮了你……（昏迷边缘，先睡觉）")};

    // F04.03  记住操作前的周和日。命令可能让时钟跨日，仅看执行后的日期无法判断是否发生了变化。
    const int weekBefore = ctx.time->week();
    const int dayBefore = ctx.time->day();

    // 第二步：只执行一次。买不起书会失败，喝咖啡会成功，两者都停在这里。
    ActionOutcome out;
    // 先看等号右边。cmd 是这次要做的动作。execute(ctx) 让它在这局游戏里做一次。结果放进左边的 out.result。
    // F01.05  cmd 的类型写作 ICommand 的引用。因为 execute 是虚函数，送礼时实际进入 GiftCommand 的实现。
    out.result = cmd.execute(ctx);
    // 两个竖线 || 读作“或者”。感叹号 ! 读作“没有”。没有成功，或者没有花时间，满足其中一项就返回。喝咖啡就停在这里。
    // F04.05  两种情况在此返回。失败看 ok，成功但不耗时看 consumedTime。只有耗时成功才继续。
    if (!out.result.ok || !out.result.consumedTime) return out;

    // 第三步：处理耗时行动的后续变化。跨周先交给周报，不能插入新的随机选择。
    finishTimedAction(ctx, cmd, out, weekBefore, dayBefore);
    // 跨周、昏迷或游戏结束时先返回。这一步不再安排新选择。
    // F04.08  跨周、昏迷或游戏结束时跳过普通事件抽取。其他情况才交给 afterAction。
    if (out.weekAdvanced || out.fainted || ctx.hasEnded()) return out;
    // 给陈默送礼成功后，socialNpc 保存陈默的编号。调度器先尝试人物邀请，没找到时再考虑随机事件。
    out.event = ctx.events->afterAction(ctx, out.result.socialNpc);
    // 这一步把行动结果交还给界面。界面可以显示提示，也可以打开刚才选出的事件。
    return out;
}

std::string Session::applyChoice(GameContext& ctx, const GameEvent& ev, int choiceIdx) {
    if (ev.choices.empty()) return "";
    // 同一段一次性故事已经答过，就在这里停下。
    // F15.02  先拦截已经作答的一次性事件，再检查下标。无效输入不能提前写入已回答标记。
    if (ev.once && ctx.flags->hasAnswered(ev.id)) return "这件事已经有了结果。";
    // 选项编号超出了范围，请玩家重新选择。
    if (choiceIdx < 0 || choiceIdx >= static_cast<int>(ev.choices.size())) return "请重新选择。";
    const auto& choice = ev.choices[static_cast<std::size_t>(choiceIdx)];

    std::string out = "你选择了：" + choice.text;
    if (!choice.reply.empty()) out += "\n" + choice.reply;
    for (const auto& effect : choice.effects) {
        // 把玩家选中那一句下面的效果逐个执行。例如帮忙会记下折扣。
        // F15.03  这一行通过共同接口执行当前效果。现金、体力、剧情标记和延迟任务各有自己的 apply 实现。
        std::string msg = effect->apply(ctx);
        if (!msg.empty()) out += "\n  · " + msg;
    }
    // 把“已经答过”记下来。即使婉拒，也会执行这一行。
    // F15.05  一组选项效果都处理完才写入回答记录，再让调度器登记冷却。具体奖励取决于所选项。
    ctx.flags->markAnswered(ev.id);
    ctx.events->markTriggered(ev);       // 随机事件冷却登记
    return out;
}
