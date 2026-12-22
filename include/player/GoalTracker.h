// 功能导读  从一份快照看多个对象怎样配合。资产来自现金与背包估值，学习状态和体力则各自向对应对象查询。
// 配套文件  src/player/GoalTracker.cpp
//
// C03  玺  把玩家状态组合成一体
// 玩家集中持有钱包、体力、背包等对象。目标和收入统计从实际交易与学期进度获取信息，供结算和显示使用。
// 自测  区分现金、持有物品和累计收入，解释卖出后哪几项改变。
#pragma once
// ============================================================
// [player/GoalTracker] 目标进度快照（组员 C）
// 只读：给 UI 画进度条/周报用；不判结局（判定归 events/EndingJudge）。
// 总资产口径必须与 EndingJudge 的 totalAssetsMin 一致：
//   现金 + TradeSystem::estimatePortfolioValue()
// ============================================================
class GameContext;

struct GoalSnapshot {
    int cash = 0;
    int inventoryValue = 0;
    // totalAssets 记录目标页面所用的资产总数。
    int totalAssets = 0;
    int targetMoney = 0;
    int studyScore = 0;
    int passScore = 0;
    int maxAffinity = 0;
    int week = 0;
    int weeks = 0;
    int day = 0;               // 0=周一 … 6=周日
    int hour = 0;              // 8..26（24 小时制）
    int stamina = 0;
    int staminaMax = 0;
    int slotsUsed = 0;
    int slotsMax = 0;
    bool failed = false;
};

class GoalTracker {
public:
    GoalSnapshot snapshot(const GameContext& ctx) const;
};
