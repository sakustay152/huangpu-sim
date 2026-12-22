#pragma once
#include <memory>
#include "core/ConfigDefs.h"
#include "core/ICommand.h"

struct SocialMenu {
    const NpcDef* npc = nullptr;
    SocialTopic topic;
    const GoodsDef* gift = nullptr;
    bool hasGift = false;

    static SocialMenu open(GameContext& ctx);
    std::unique_ptr<ICommand> choose(int number) const;
};
