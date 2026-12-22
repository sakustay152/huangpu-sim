// 功能导读  从一份快照看多个对象怎样配合。资产来自现金与背包估值，学习状态和体力则各自向对应对象查询。
// 跨文件追踪  F18。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/player/GoalTracker.h
//
// C03  玺  把玩家状态组合成一体
// 玩家集中持有钱包、体力、背包等对象。目标和收入统计从实际交易与学期进度获取信息，供结算和显示使用。
// 自测  区分现金、持有物品和累计收入，解释卖出后哪几项改变。
#include "player/GoalTracker.h"

#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "player/Energy.h"
#include "player/Inventory.h"
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "story/NpcSystem.h"
#include "time/TimeSystem.h"

GoalSnapshot GoalTracker::snapshot(const GameContext& ctx) const {
    GoalSnapshot s;
    const BalanceDef& b = ctx.config.balance();

    // 先查看当前现金。
    s.cash = ctx.player->wallet().get();
    // 再计算背包物品的估计价值。
    // F18.05  生成目标快照时向交易系统查询背包估值，避免目标页另写一份估价公式。
    s.inventoryValue = ctx.trade->estimatePortfolioValue(ctx);  // 别重写公式
    // 两项相加。如果现金 70，背包值 30，这里就填 100。
    // F18.06  这里的总资产口径是现金加背包估值。不要把流水累计额或虚拟行情页的市值再加进这个字段。
    s.totalAssets = s.cash + s.inventoryValue;
    s.targetMoney = b.targetMoney;

    s.studyScore = ctx.player->studyScore();
    s.passScore = b.passScore;
    s.failed = ctx.player->study().failed();
    s.maxAffinity = ctx.npcs->maxAffinity();

    s.week = ctx.time->week();
    s.weeks = b.weeks;
    s.day = ctx.time->day();
    s.hour = ctx.time->hour();

    s.stamina = ctx.player->energy().get();
    s.staminaMax = ctx.player->energy().max();
    s.slotsUsed = ctx.player->inventory().usedSlots();
    s.slotsMax = ctx.player->inventory().capacity();
    return s;
}
