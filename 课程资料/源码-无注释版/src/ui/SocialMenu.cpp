#include "ui/SocialMenu.h"
#include "actions/Commands.h"
#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "player/Player.h"
#include "story/NpcSystem.h"

SocialMenu SocialMenu::open(GameContext& ctx) {
    SocialMenu menu;
    const auto* place = ctx.config.location(ctx.locationId);
    if (!place || place->npcId.empty()) return menu;
    menu.npc = ctx.config.npc(place->npcId);
    if (!menu.npc) return menu;

    menu.topic = ctx.npcs->drawTopic(place->npcId, ctx.rng);
    const auto* pool = ctx.config.socialPool(place->npcId);
    if (pool) menu.gift = ctx.config.goods(pool->giftGoods);
    menu.hasGift = menu.gift && ctx.player->inventory().find(menu.gift->id);
    return menu;
}

std::unique_ptr<ICommand> SocialMenu::choose(int number) const {
    if (!npc) return nullptr;
    if (number == 4 && hasGift) return std::make_unique<GiftCommand>(npc->id);
    if (number < 1 || number > 3 || number > static_cast<int>(topic.choices.size()))
        return nullptr;
    const auto& choice = topic.choices[number - 1];
    return std::make_unique<SocialPickCommand>(npc->id, choice.text, choice.delta, choice.reply);
}
