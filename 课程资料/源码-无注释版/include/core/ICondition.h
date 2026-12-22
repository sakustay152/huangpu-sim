#pragma once
#include <string>

class GameContext;

class ICondition {
public:
    virtual ~ICondition() = default;

    virtual bool test(const GameContext& ctx) const = 0;
};
