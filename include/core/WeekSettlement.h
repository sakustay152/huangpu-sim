// 功能导读  周报的周数来自刚结束的那一周。按 run 的调用顺序读各项费用和变化，再去窗口看 rep_ 在哪里显示。
// 配套文件  src/core/WeekSettlement.cpp
//
// A08  林  在正确的一周结算
// 时间对象报告跨周，结算服务读取刚结束的那周，处理收支、学习和到期效果，再决定是否需要新周。
// 自测  在最后一个周日睡觉，确认只结算一次且不进入第十九周。
#pragma once
// ============================================================
// [core/WeekSettlement] 周日结算（组长 A 维护）
// Template Method 模式（分工 9）：结算的"步骤与顺序"固定在 run()，
// 每一步是受保护的虚函数 —— B/C/D 以后重写某一步（如精力结算）
// 不需要动主流程，顺序也不会被改乱。
// ============================================================
#include <vector>

#include "util/Json.h"

class GameContext;
class SaveManager;

class WeekSettlement {
public:
    struct Report {
        // 周报有一格专门记周数，初始填 0。
        int week = 0;
        int moneyBefore = 0;
        int moneyAfter = 0;
        bool semesterOver = false;
        std::vector<std::string> lines;
    };

    explicit WeekSettlement(GameContext& ctx) : ctx_(ctx) {}
    virtual ~WeekSettlement() = default;

    // 按 8 快进只负责逐日过完本周。进入周一时先停下，由调用者决定是否结算。
    static void skipRemainingDays(GameContext& ctx);

    // 批量模拟只调用 run。主窗口调用 runAndSave，把结算后的进度存到自动档。
    Report run();
    Report runAndSave(SaveManager& saves);

protected:
    GameContext& ctx_;
    Report rep_;

    virtual void chargeExpenses();        // 每周生活费支出
    virtual void settleStudy();           // 一周没学习扣平时分
    virtual void applyScheduledEffects(); // 延迟效果（如室友还钱）
    virtual void settleStocks();          // 股票融资利息 + 周结算时股价走一格
    virtual void settleEnergy();          // 每周体力回血
    virtual void beginNewWeek();          // 日期已翻周，只做冷却递减和通知
    virtual void refreshMarketAndRumors(); // 行情周刷新 + 新情报
};
