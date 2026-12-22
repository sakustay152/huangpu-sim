#pragma once
#include <string>

#include "core/ICommand.h"

class GameContext;
class GameEvent;

struct ActionOutcome {
    ActionResult result;
    const GameEvent* event = nullptr;
    bool fainted = false;
    bool weekAdvanced = false;
};

class Session {
public:
    static ActionOutcome runAction(GameContext& ctx, const ICommand& cmd);

    static std::string applyChoice(GameContext& ctx, const GameEvent& ev, int choiceIdx);
};
