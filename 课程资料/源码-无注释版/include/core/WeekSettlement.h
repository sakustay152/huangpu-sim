#pragma once
#include <vector>

#include "util/Json.h"

class GameContext;
class SaveManager;

class WeekSettlement {
public:
    struct Report {
        int week = 0;
        int moneyBefore = 0;
        int moneyAfter = 0;
        bool semesterOver = false;
        std::vector<std::string> lines;
    };

    explicit WeekSettlement(GameContext& ctx) : ctx_(ctx) {}
    virtual ~WeekSettlement() = default;

    static void skipRemainingDays(GameContext& ctx);

    Report run();
    Report runAndSave(SaveManager& saves);

protected:
    GameContext& ctx_;
    Report rep_;

    virtual void chargeExpenses();
    virtual void settleStudy();
    virtual void applyScheduledEffects();
    virtual void settleStocks();
    virtual void settleEnergy();
    virtual void beginNewWeek();
    virtual void refreshMarketAndRumors();
};
