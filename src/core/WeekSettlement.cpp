#include "core/WeekSettlement.h"

#include <algorithm>

#include "core/ConfigDefs.h"
#include "core/ConfigManager.h"
#include "core/DomainEvents.h"
#include "core/EventBus.h"
#include "core/GameContext.h"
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

WeekSettlement::Report WeekSettlement::run() {
    rep_ = Report{};
    rep_.week = ctx_.time->settledWeek(); // 周翻转后结算：结算的是刚结束的那一周
    rep_.moneyBefore = ctx_.player->wallet().get();

    chargeExpenses();
    settleStudy();
    applyScheduledEffects();
    settleStocks();
    settleEnergy();
    checkMilestones();
    beginNewWeek();
    refreshMarketAndRumors();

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
    const int preExamScore = ctx_.player->studyScore(); // 期末考试前的平时分
    StudyWeekOutcome o = ctx_.player->study().onWeekEnd(
        ctx_.time->settledWeek(), ctx_.time->lastWeekStudied());

    if (o.decay > 0)
        rep_.lines.push_back("这周一次都没学习，平时分 -" + std::to_string(o.decay) +
                             "（当前 " + std::to_string(ctx_.player->studyScore()) + "）");

    if (o.midtermWarn)
        rep_.lines.push_back("【期中警告】平时分 " +
                             std::to_string(ctx_.player->studyScore()) +
                             " 低于警戒线 " +
                             std::to_string(ctx_.config.balance().warnScore) +
                             "，期末再不冲刺要挂科了！");

    if (o.examHeld)
        rep_.lines.push_back("【期末考试】得分 " + std::to_string(o.examScore) +
                             "（考前平时分 " + std::to_string(preExamScore) +
                             " ± 考场波动）");

    if (o.failedNow) {
        ctx_.flags->set("failed");
        const int fee = std::min(o.retakeFee, ctx_.player->wallet().get());
        if (fee > 0) ctx_.player->wallet().spend(fee);
        rep_.lines.push_back("【期末】考试 " +
                             std::to_string(ctx_.player->studyScore()) +
                             " 分，挂科了……补考费 -¥" + std::to_string(fee));
    } else if (ctx_.time->settledWeek() == ctx_.config.balance().weeks) {
        rep_.lines.push_back("【期末】考试 " +
                             std::to_string(ctx_.player->studyScore()) + " 分，稳过！");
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
    for (const auto& message : ctx_.events->applyDueEffects(ctx_))
        rep_.lines.push_back("【此前的约定】" + message);
    // R4：NPC 回礼 —— 好感 ≥80 的 NPC 每周 60% 概率回赠专属礼物
    for (const auto& n : ctx_.config.npcs()) {
        if (ctx_.npcs->affinity(n.id) < 80) continue;
        const SocialPoolDef* pool = ctx_.config.socialPool(n.id);
        if (!pool || pool->giftGoods.empty()) continue;
        if (!ctx_.rng.chance(0.60)) continue;
        const GoodsDef* g = ctx_.config.goods(pool->giftGoods);
        if (!g) continue;
        ctx_.player->inventory().add(pool->giftGoods, 1, 0.0, g->slots);
        rep_.lines.push_back("【回礼】" + n.name + "偷偷塞给你一件「" + g->name +
                             "」（好感满了，TA记得你的好）");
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
    ctx_.npcs->applyWeeklyDecay(ctx_.config.balance().affinityDecay,
                                ctx_.time->settledWeek());
    // 本周时间利用统计（v2 时间系统的周报亮点）
    const auto& wh = ctx_.time->weeklyHours();
    if (!wh.empty()) {
        std::string parts;
        for (const auto& [tag, h] : wh) parts += tag + " " + std::to_string(h) + "h · ";
        rep_.lines.push_back("本周时间利用：" + parts.substr(0, parts.size() - 3));
    }
    // 昏迷造成的体力上限扣减在周结算时恢复；睡眠回体力由睡觉机制负责
    ctx_.player->energy().restoreMax(ctx_.config.balance().staminaMax);
    ctx_.time->clearWeeklyHours();
}

void WeekSettlement::checkMilestones() {
    // 期中警告/期末判定/奖学金/补考费已并入 settleStudy（C，W4）
}

void WeekSettlement::beginNewWeek() {
    // 周数已在 TimeSystem::advanceDay 中翻转；这里只做冷却递减与广播
    ctx_.events->onWeekStart(); // 事件冷却递减
    ctx_.bus.publish(WeekStartedEvent{ctx_.time->week()});
}

void WeekSettlement::refreshMarketAndRumors() {
    int newWeek = ctx_.time->week();
    ctx_.market->syncWeek(newWeek);
    ctx_.market->onWeekStart();   // 新一周趋势（消化上周的情报）
    ctx_.market->rollRumor();     // 摇下周的新情报
    // R3：室友好友情报翻倍 —— 好感 ≥60 追加一条好友密报
    if (ctx_.npcs->affinity("roommate") >= 60) ctx_.market->rollExtraRumor();
    ctx_.rumors = ctx_.market->rumorTexts();
    if (!ctx_.rumors.empty())
        rep_.lines.push_back(ctx_.rumors.front());
}
