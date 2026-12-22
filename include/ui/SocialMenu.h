// 功能导读  open 保存这一轮的人物和题目，choose 把编号变成命令。执行后才会真正扣礼物或改变好感。
// 配套文件  src/ui/SocialMenu.cpp
//
// E09  天  鼠标和键盘共用社交菜单
// 进入页面时只抽一次题并检查礼物。选择时按屏幕编号生成聊天或送礼命令，实际消耗交给命令执行。
// 自测  背包只有一张咖啡券，区分打开菜单、选中礼物、执行成功三个时刻。
#pragma once
#include <memory>
#include "core/ConfigDefs.h"
#include "core/ICommand.h"

// 打开社交页时生成一次。鼠标与键盘共用这份菜单，重绘时不重新抽题。
// SocialMenu 是按键与点击共用的社交菜单。下面四行是它记住的内容。
struct SocialMenu {
    // npc 指向当前同学的资料。nullptr 表示这里还没有人。
    const NpcDef* npc = nullptr;
    // topic 记住本次抽到的话题和选项顺序。换行、移动鼠标都不会重抽。
    SocialTopic topic;
    // gift 是这位同学喜欢的礼物。知道喜欢什么，和背包里有没有，是两个问题。
    const GoodsDef* gift = nullptr;
    // hasGift 是一个只回答是或否的值。刚开始先记为否。
    bool hasGift = false;

    static SocialMenu open(GameContext& ctx);
    std::unique_ptr<ICommand> choose(int number) const;
};
