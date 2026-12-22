#pragma once
class ITimeListener {
public:
    virtual ~ITimeListener() = default;

    virtual void onDayTick() = 0;

    virtual void onWeekStart() = 0;
};
