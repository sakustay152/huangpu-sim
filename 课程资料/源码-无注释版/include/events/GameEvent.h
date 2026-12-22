#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/IEvent.h"

class GameContext;
class ICondition;
class IEffect;

class GameEvent : public IEvent {
public:
    struct Choice {
        std::string text;
        std::vector<std::unique_ptr<IEffect>> effects;
        std::string reply;
    };

    std::string id, name, text;
    std::vector<Choice> choices;
    std::vector<std::unique_ptr<ICondition>> conditions;
    bool once = false;

    bool canTrigger(const GameContext& ctx) const override;
    void apply(GameContext& ctx) const override;

    virtual int weight(const GameContext& ctx) const { (void)ctx; return 1; }
};

class RandomEvent : public GameEvent {
public:
    int weightValue = 10;
    int cooldownWeeks = 2;
    int weight(const GameContext& ctx) const override { (void)ctx; return weightValue; }
};

class FixedEvent : public GameEvent {
public:
    int week = 1;
    bool canTrigger(const GameContext& ctx) const override;
};

class NpcEvent : public GameEvent {
public:
    std::string npcId;
    int minAffinity = 0;
    int firstWeek = 1, lastWeek = 18;
    bool canTrigger(const GameContext& ctx) const override;
};
