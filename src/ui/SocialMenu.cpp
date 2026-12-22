// 功能导读  open 保存这一轮的人物和题目，choose 把编号变成命令。执行后才会真正扣礼物或改变好感。
// 跨文件追踪  F01、F02。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/ui/SocialMenu.h
//
// E09  天  鼠标和键盘共用社交菜单
// 进入页面时只抽一次题并检查礼物。选择时按屏幕编号生成聊天或送礼命令，实际消耗交给命令执行。
// 自测  背包只有一张咖啡券，区分打开菜单、选中礼物、执行成功三个时刻。
#include "ui/SocialMenu.h"
#include "actions/Commands.h"
#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "player/Player.h"
#include "story/NpcSystem.h"

SocialMenu SocialMenu::open(GameContext& ctx) {
    SocialMenu menu;
    // F02.02  用当前位置查找驻留同学。没有人物时返回空菜单，画面会提示去哪里找人。
    const auto* place = ctx.config.location(ctx.locationId);
    // 到食堂时没有同学可以对话，就返回空菜单。
    if (!place || place->npcId.empty()) return menu;
    menu.npc = ctx.config.npc(place->npcId);
    if (!menu.npc) return menu;

    // 到图书馆时，抽出陈默的一道题。只在打开页面时做一次。
    menu.topic = ctx.npcs->drawTopic(place->npcId, ctx.rng);
    const auto* pool = ctx.config.socialPool(place->npcId);
    if (pool) menu.gift = ctx.config.goods(pool->giftGoods);
    // 先查看有没有礼物资料，再在背包中查找。两项都成立才允许送礼。
    menu.hasGift = menu.gift && ctx.player->inventory().find(menu.gift->id);
    return menu;
}

// 这里只准备命令。执行命令时才检查体力、扣除礼物和更新好感。
std::unique_ptr<ICommand> SocialMenu::choose(int number) const {
    // 没有同学就不给命令。这里的 nullptr 可以读成“什么也不做”。
    if (!npc) return nullptr;
    // 选 4 并且有礼物时，准备一条 GiftCommand。现在还没有扣咖啡券。
    // F01.03  只有菜单记得背包里有礼物，才创建 GiftCommand。对象只保存收礼人的编号，背包此时仍有券。
    if (number == 4 && hasGift) return std::make_unique<GiftCommand>(npc->id);
    // 数字 0、5 或不存在的选项都会被挡住。不要用它们去找数组中的文字。
    if (number < 1 || number > 3 || number > static_cast<int>(topic.choices.size()))
        return nullptr;
    // 选择第 1 句时，用 1 减 1 得到下标 0。第 3 句对应下标 2。
    // F02.06  玩家点第 1 项，取本轮副本下标 0 的选项。命令会记下该项的文字、分值和回复。
    const auto& choice = topic.choices[number - 1]; // 屏幕第 1 项对应数组下标 0。
    // 文字、好感变化、回应都从同一条选项里取。打乱顺序后仍能对上。
    return std::make_unique<SocialPickCommand>(npc->id, choice.text, choice.delta, choice.reply);
}
