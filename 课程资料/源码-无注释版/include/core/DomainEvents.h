#pragma once
#include <string>

struct TradeCompletedEvent {
    std::string goodsId;
    int qty = 0;
    int total = 0;
    bool isBuy = false;
};

struct WeekStartedEvent {
    int week = 1;
};

struct EndingDecidedEvent {
    std::string endingId;
    std::string title;
};

struct ActionTakenEvent {
    std::string actionName;
};
