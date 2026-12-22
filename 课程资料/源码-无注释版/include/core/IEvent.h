#pragma once
#include <string>

class GameContext;

class IEvent {
public:
    virtual ~IEvent() = default;

    virtual bool canTrigger(const GameContext& ctx) const = 0;

    virtual void apply(GameContext& ctx) const = 0;
};
