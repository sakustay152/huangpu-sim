// 功能导读  周报的周数来自刚结束的那一周。按 run 的调用顺序读各项费用和变化，再去窗口看 rep_ 在哪里显示。
// 跨文件追踪  F10、F12、F15。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/core/WeekSettlement.h
//
// A08  林  在正确的一周结算
// 时间对象报告跨周，结算服务读取刚结束的那周，处理收支、学习和到期效果，再决定是否需要新周。
// 自测  在最后一个周日睡觉，确认只结算一次且不进入第十九周。
#include "core/WeekSettlement.h"

#include <algorithm>

#include "core/ConfigDefs.h"
#include "core/ConfigManager.h"
#include "core/DomainEvents.h"
#include "core/EventBus.h"
#include "core/GameContext.h"
#include "save/SaveManager.h"
#include "economy/Market.h"
#include "events/EventScheduler.h"
#include "player/Inventory.h"
#include "player/Player.h"
#include "player/StudySystem.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "stock/StockSystem.h"
#include "time/TimeSystem.h"
#include "util/JsonUtil.h"

// 这里只推进剩下的日子，真正计算这一周的收入、费用和成绩交给结算函数。
void WeekSettlement::skipRemainingDays(GameContext& ctx) {
    // 逐天推进，不能直接把周数加一。每天的天气、库存和记录都需要刷新。
    while (!ctx.time->isSemesterOver()) {
        const bool newWeek = ctx.time->advanceDay();
        ctx.player->energy().restoreFull();
        ctx.handleNewDay();
        ctx.stock->onTick(ctx);
        if (newWeek) break;
    }
}

// 界面结算后还要留一份自动档。练习只用 run，所以不会向磁盘写入一局游戏。
WeekSettlement::Report WeekSettlement::runAndSave(SaveManager& saves) {
    // F12.02  先运行结算再存档，避免恢复自动档后再扣本周费用。写盘失败会在周报里追加提示。
    Report report = run();  // 先把本周账算完。重新读档时就不必再扣一次生活费。
    std::string error;
    if (!saves.saveGame(SaveManager::kAutoSlot, ctx_, error))
        report.lines.push_back("自动存档失败，请检查存档目录和磁盘空间。");
    return report;
}

WeekSettlement::Report WeekSettlement::run() {
    rep_ = Report{};
    // 把刚结束的周数写进周报。时钟刚翻到 19，结算的就是 18。
    // F12.03  记录刚结束的周数和结算前现金。后面的每项费用与奖励都会影响结算后现金。
    rep_.week = ctx_.time->settledWeek(); // 周翻转后结算：结算的是刚结束的那一周
    rep_.moneyBefore = ctx_.player->wallet().get();

    // 先算这一周的固定支出。
    // F12.04  按顺序处理生活费、学业、延迟效果、虚拟持仓和体力。改动先后顺序可能改变后续判断。
    chargeExpenses();
    // 接着处理学习结果。
    settleStudy();
    applyScheduledEffects();
    settleStocks();
    settleEnergy();
    // 感叹号读成“没有”。只有游戏还没结束，才执行下面的新周步骤。
    // F12.07  只有游戏仍在继续才通知各系统进入新周。期末仍会保留最后一份周报。
    if (!ctx_.hasEnded()) {
        beginNewWeek();
        refreshMarketAndRumors();
    }

    rep_.moneyAfter = ctx_.player->wallet().get();
    rep_.semesterOver = ctx_.time->isSemesterOver();
    return rep_;
}

void WeekSettlement::chargeExpenses() {
    int expense = std::min(ctx_.config.balance().weeklyExpense, ctx_.player->wallet().get());
    if (expense > 0) ctx_.player->wallet().spend(expense);
    rep_.lines.push_back("生活费支出 -¥" + std::to_string(expense) +
                         "（余额 ¥" + std::to_string(ctx_.player->wallet().get()) + "）");
}

void WeekSettlement::settleStudy() {
    const int startingScore = ctx_.player->studyScore();
    // F10.05  此时日历可能已指向下一周。应传入刚结束的周数和翻周前保留的学习标记。
    StudyWeekOutcome o = ctx_.player->study().onWeekEnd(
        ctx_.time->settledWeek(), ctx_.time->lastWeekStudied());

    const int preExamScore = startingScore - o.decay;
    if (o.decay > 0)
        rep_.lines.push_back("本周未学习，平时分 " + std::to_string(startingScore) +
                             " → " + std::to_string(preExamScore) + "（-" + std::to_string(o.decay) + "）");

    if (o.midtermWarn)
        rep_.lines.push_back("【期中警告】平时分 " +
                             std::to_string(ctx_.player->studyScore()) +
                             " 低于警戒线 " +
                             std::to_string(ctx_.config.balance().warnScore) +
                             "，期末再不冲刺要挂科了！");

    if (!o.examHeld) return;
    const int change = o.examScore - preExamScore;
    rep_.lines.push_back("【期末考试】考前 " + std::to_string(preExamScore) + " 分，临场表现 " +
                         (change >= 0 ? "+" : "") + std::to_string(change) +
                         " 分，最终 " + std::to_string(o.examScore) + " 分。");
    if (o.failedNow) {
        ctx_.flags->set("failed");
        const int fee = std::max(0, std::min(o.retakeFee, ctx_.player->wallet().get()));
        if (fee > 0) ctx_.player->wallet().spend(fee);
        rep_.lines.push_back("未达及格线，补考费 -¥" + std::to_string(fee));
    } else {
        rep_.lines.push_back("期末考试通过。");
        if (o.scholarship > 0) {
            ctx_.player->wallet().add(o.scholarship);
            rep_.lines.push_back("【奖学金】考试 ≥" +
                                 std::to_string(ctx_.config.balance().scholarshipScore) +
                                 "，获得奖学金 +¥" + std::to_string(o.scholarship));
        }
    }
}

void WeekSettlement::applyScheduledEffects() {
    // 延迟效果到期的本周生效（如借室友的钱被归还）
    // F15.07  周末主动检查到期任务。这个入口与玩家刚点击选项时的入口处于不同时间。
    ctx_.events->applyDueEffects(ctx_);
    // R4：NPC 回礼 —— 好感 ≥80 的 NPC 每周 60% 概率回赠专属礼物
    for (const auto& n : ctx_.config.npcs()) {
        if (ctx_.npcs->affinity(n.id) < 80) continue;
        const SocialPoolDef* pool = ctx_.config.socialPool(n.id);
        if (!pool || pool->giftGoods.empty()) continue;
        if (!ctx_.rng.chance(0.60)) continue;
        const GoodsDef* g = ctx_.config.goods(pool->giftGoods);
        if (!g) continue;
        ctx_.player->inventory().add(pool->giftGoods, 1, 0.0, g->slots);
        rep_.lines.push_back("【回礼】" + n.name + "给你留了一份「" + g->name + "」。");
    }
}

void WeekSettlement::settleStocks() {
    // 融资负债按周计息（先计息再走价格，爆仓在此触发）
    long long interest = ctx_.stock->chargeWeeklyInterest();
    if (interest > 0)
        rep_.lines.push_back("【股市】融资利息 -¥" + std::to_string(interest) +
                             "（负债按周计息；杠杆越高利率越高）");
    // 周分红除息：持股时按概率派现（先分红再波动）
    const double div = ctx_.stock->maybeDividend(ctx_);
    if (div > 0.0) {
        ctx_.player->wallet().add(static_cast<int>(div));
        ctx_.player->addIncomeDiv(static_cast<long long>(div)); // R10：分红统计
        rep_.lines.push_back("【股市】浦江文旅分红派现 +¥" + std::to_string(static_cast<int>(div)) +
                             "（股价已除息回落）");
    }
    ctx_.stock->onTick(ctx_); // 周日股价也波动一格
    if (const std::string& n = ctx_.stock->notice(); !n.empty())
        rep_.lines.push_back("【股市】" + n);
}

void WeekSettlement::settleEnergy() {
    // 好感自然衰减：本周没互动的 NPC 好感 -N（v2 社交维系压力）
    // F12.05  根据刚结束的一周判断好感是否衰减。还要把本周分类用时写进周报，再清空计时表。
    ctx_.npcs->applyWeeklyDecay(ctx_.config.balance().affinityDecay,
                                ctx_.time->settledWeek());
    // 本周时间利用统计（v2 时间系统的周报亮点）
    const auto& wh = ctx_.time->weeklyHours();
    if (!wh.empty()) {
        std::string parts;
        for (const auto& [tag, hours] : wh) {
            if (!parts.empty()) parts += " · ";
            parts += tag + " " + std::to_string(hours) + "h";
        }
        rep_.lines.push_back("本周时间利用：" + parts);
    }
    // 昏迷造成的体力上限扣减在周结算时恢复；睡眠回体力由睡觉机制负责
    ctx_.player->energy().restoreMax(ctx_.config.balance().staminaMax);
    ctx_.time->clearWeeklyHours();
}

void WeekSettlement::beginNewWeek() {
    // 周数已在 TimeSystem::advanceDay 中翻转；这里只做冷却递减与广播
    ctx_.events->onWeekStart(); // 事件冷却递减
    ctx_.bus.publish(WeekStartedEvent{ctx_.time->week()});
}

void WeekSettlement::refreshMarketAndRumors() {
    int newWeek = ctx_.time->week();
    ctx_.market->syncWeek(newWeek);
    // F12.08  先用上周留下的消息计算趋势，之后才产生供下一周使用的消息，避免把旧内容提前覆盖。
    ctx_.market->onWeekStart();   // 新一周趋势（消化上周的情报）
    ctx_.market->rollRumor();     // 摇下周的新情报
    // R3：室友好友情报翻倍 —— 好感 ≥60 追加一条好友密报
    if (ctx_.npcs->affinity("roommate") >= 60) ctx_.market->rollExtraRumor();
    ctx_.rumors = ctx_.market->rumorTexts();
    if (!ctx_.rumors.empty())
        rep_.lines.push_back(ctx_.rumors.front());
}
