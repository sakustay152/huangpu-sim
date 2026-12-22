#pragma once
#include "core/ConfigDefs.h"

class GameContext;

class EndingJudge {
public:
    static const EndingDef* judge(const GameContext& ctx);
};
