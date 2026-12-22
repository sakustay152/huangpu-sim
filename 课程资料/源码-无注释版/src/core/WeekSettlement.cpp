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

void WeekSettlement::skipRemainingDays(GameContext& ctx) {
    while (!ctx.time->isSemesterOver()) {
        const bool newWeek = ctx.time->advanceDay();
        ctx.player->energy().restoreFull();
        ctx.handleNewDay();
        ctx.stock->onTick(ctx);
        if (newWeek) break;
    }
}

WeekSettlement::Report WeekSettlement::runAndSave(SaveManager& saves) {
    Report report = run();
    std::string error;
    if (!saves.saveGame(SaveManager::kAutoSlot, ctx_, error))
        report.lines.push_back("自动存档失败，请检查存档目录和磁盘空间。");
    return report;
}

WeekSettlement::Report WeekSettlement::run() {
    rep_ = Report{};
    rep_.week = ctx_.time->settledWeek();
    rep_.moneyBefore = ctx_.player->wallet().get();

    chargeExpenses();
    settleStudy();
    applyScheduledEffects();
    settleStocks();
    settleEnergy();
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
    ctx_.events->applyDueEffects(ctx_);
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
    long long interest = ctx_.stock->chargeWeeklyInterest();
    if (interest > 0)
        rep_.lines.push_back("【股市】融资利息 -¥" + std::to_string(interest) +
                             "（负债按周计息；杠杆越高利率越高）");
    const double div = ctx_.stock->maybeDividend(ctx_);
    if (div > 0.0) {
        ctx_.player->wallet().add(static_cast<int>(div));
        ctx_.player->addIncomeDiv(static_cast<long long>(div));
        rep_.lines.push_back("【股市】浦江文旅分红派现 +¥" + std::to_string(static_cast<int>(div)) +
                             "（股价已除息回落）");
    }
    ctx_.stock->onTick(ctx_);
    if (const std::string& n = ctx_.stock->notice(); !n.empty())
        rep_.lines.push_back("【股市】" + n);
}

void WeekSettlement::settleEnergy() {
    ctx_.npcs->applyWeeklyDecay(ctx_.config.balance().affinityDecay,
                                ctx_.time->settledWeek());
    const auto& wh = ctx_.time->weeklyHours();
    if (!wh.empty()) {
        std::string parts;
        for (const auto& [tag, hours] : wh) {
            if (!parts.empty()) parts += " · ";
            parts += tag + " " + std::to_string(hours) + "h";
        }
        rep_.lines.push_back("本周时间利用：" + parts);
    }
    ctx_.player->energy().restoreMax(ctx_.config.balance().staminaMax);
    ctx_.time->clearWeeklyHours();
}

void WeekSettlement::beginNewWeek() {
    ctx_.events->onWeekStart();
    ctx_.bus.publish(WeekStartedEvent{ctx_.time->week()});
}

void WeekSettlement::refreshMarketAndRumors() {
    int newWeek = ctx_.time->week();
    ctx_.market->syncWeek(newWeek);
    ctx_.market->onWeekStart();
    ctx_.market->rollRumor();
    if (ctx_.npcs->affinity("roommate") >= 60) ctx_.market->rollExtraRumor();
    ctx_.rumors = ctx_.market->rumorTexts();
    if (!ctx_.rumors.empty())
        rep_.lines.push_back(ctx_.rumors.front());
}
