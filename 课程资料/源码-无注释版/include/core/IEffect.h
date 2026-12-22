#pragma once
#include <string>

class GameContext;

class IEffect {
public:
    virtual ~IEffect() = default;

    virtual std::string apply(GameContext& ctx) const = 0;

    virtual int estimateMoneyDelta() const { return 0; }
};
