#pragma once
class GameContext;

struct GoalSnapshot {
    int cash = 0;
    int inventoryValue = 0;
    int totalAssets = 0;
    int targetMoney = 0;
    int studyScore = 0;
    int passScore = 0;
    int maxAffinity = 0;
    int week = 0;
    int weeks = 0;
    int day = 0;
    int hour = 0;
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
