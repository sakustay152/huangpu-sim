#pragma once
#include <memory>
#include <string>

class GameContext;
class GameEvent;

class IChoiceResolver {
public:
    virtual ~IChoiceResolver() = default;
    virtual int chooseChoice(const GameEvent& ev, const GameContext& ctx) const = 0;
};

class BotStrategy {
public:
    virtual ~BotStrategy() = default;
    virtual std::string name() const = 0;

    virtual bool takeTurn(GameContext& ctx) = 0;
};

std::unique_ptr<BotStrategy> makeStrategy(const std::string& name);

const IChoiceResolver& defaultResolver();
