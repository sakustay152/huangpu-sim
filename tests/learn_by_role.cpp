// 功能导读  先选 lessonA 到 lessonE 之一。每个 check 比较实际值和预期值。看完结果后回到对应功能找改变数据的语句。
// 跨文件追踪  F26。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
//
// A16  林  每次演示都新建一局。这里只读 data，不打开真实存档。
// 先在文件末尾的 runLesson 找到自己的字母，再跳到相应函数。
#include <iostream>
#include <stdexcept>
#include <string>
#include "actions/Commands.h"
#include "core/ConfigManager.h"
#include "core/EventBus.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "core/Session.h"
#include "core/WeekSettlement.h"
#include "economy/Market.h"
#include "events/EventScheduler.h"
#include "events/GameEvent.h"
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"
#include "ui/SocialMenu.h"
// Windows 下由 learn.bat 切换到 UTF-8。

// 用同一句话输出题目、实际值和预期值。条件不符时告诉学习者哪一步出了问题。
void check(const std::string& question, int actual, int expected) {
    std::cout << "  " << question << "    实际 " << actual << "    预期 " << expected << "\n";
    if (actual != expected) throw std::runtime_error(question);
}

// 先比较喝咖啡、买书两个动作，再观察周报和时钟。
void lessonA(GameContext& game) {
    std::cout << "\nA 林  成功一定会推进时间吗？\n";
    game.player->energy().spend(10);
    game.player->inventory().add("coffee_ticket", 1, 0, 1);
    const auto coffee = Session::runAction(game, CaffeineCommand());
    check("喝咖啡成功（1 表示是）", coffee.result.ok, 1);
    // F26.02  林的实验先检查喝咖啡后仍为 8 点，再检查买书后是 9 点，最后对比周报和时钟的周数。
    check("喝完咖啡的时钟", game.time->hour(), 8);

    const MarketTradeCommand buy(MarketSide::Buy, "used_book", 1);
    Session::runAction(game, buy);
    check("买完一本书的时钟", game.time->hour(), 9);
    WeekSettlement::skipRemainingDays(game);
    const auto report = WeekSettlement(game).run();
    check("周报属于第几周", report.week, 1);
    check("时钟已到第几周", game.time->week(), 2);
}

// B09  铁  从同一行报价中区分库存、限额和买价。
void lessonB(GameContext& game) {
    std::cout << "\nB 铁  货架上有 24 本，今天就能买 24 本吗？\n";
    const auto row = game.market->listingAt("dorm", "used_book");
    check("初始库存", row.stockLeft, 24);
    check("今天可买", row.quotaLeft, 8);
    check("列表买价与单独询价之差", row.buyPrice - game.market->buyPrice("dorm", "used_book"), 0);
    // F26.03  铁的实验直接操作货架。拿走一本后库存和限额都减一，观察 24 与 8 如何变成 23 与 7。
    game.market->consumeQuota("dorm", "used_book", 1);
    check("拿走一本后的库存", game.market->stockLeft("dorm", "used_book"), 23);
    check("拿走一本后今天还能买", game.market->quotaLeft("dorm", "used_book"), 7);
}

// C11  玺  在购买前后各读一次状态，失败时不应有任何扣减。
void lessonC(GameContext& game) {
    std::cout << "\nC 玺  剩余限额是 7 本，再买 8 本会发生什么？\n";
    game.trade->buy(game, "used_book", 1);
    const int cash = game.player->wallet().get();
    const int hour = game.time->hour();
    // F26.04  玺的实验故意超量。检查失败标记之后还要比对现金、时钟、库存和背包，防止失败时只改了一半。
    const auto result = game.trade->buy(game, "used_book", 8);
    check("第二笔是否成交（0 表示否）", result.ok, 0);
    check("多扣的现金", cash - game.player->wallet().get(), 0);
    check("多走的小时数", game.time->hour() - hour, 0);
    check("剩余库存", game.market->stockLeft("dorm", "used_book"), 23);
    const auto* book = game.player->inventory().find("used_book");
    check("背包中的书", book ? book->qty : 0, 1);
}

// D09  昀  拒绝邀请与没有回答过是两件事。
void lessonD(GameContext& game) {
    std::cout << "\nD 昀  婉拒帮忙后，还会收到同一个邀请吗？\n";
    game.locationId = "library";
    game.npcs->addAffinity("senior", 32);
    game.player->inventory().add("coffee_ticket", 1, 0, 1);
    const auto gift = Session::runAction(game, GiftCommand("senior"));
    check("陈默收礼后的好感", game.npcs->affinity("senior"), 40);
    check("收到资料柜邀请", gift.event && gift.event->id == "senior_notes", 1);
    // F26.05  昀的实验选下标 1，也就是第二个回答。已经回答、没有获得折扣、无法重复触发三件事要同时成立。
    Session::applyChoice(game, *gift.event, 1); // 下标从 0 开始，1 是第二个选项。
    check("已经回答", game.flags->hasAnswered("senior_notes"), 1);
    check("已经拿到折扣", game.flags->has("senior_notes"), 0);
    check("还能触发同一段故事", game.events->npcStory(game, "senior") != nullptr, 0);
}

// E09  天  逐一比较打开菜单、选中、执行三个时刻。
void lessonE(GameContext& game) {
    std::cout << "\nE 天  选中第四项时，咖啡券已经用了吗？\n";
    game.locationId = "library";
    auto& bag = game.player->inventory();
    bag.add("coffee_ticket", 1, 0, 1);
    const auto menu = SocialMenu::open(game);
    check("打开菜单后券还在", bag.find("coffee_ticket") != nullptr, 1);
    // F26.06  天的实验先选第四项。命令已创建而券仍在，执行后才消失，重复执行必须失败。
    auto gift = menu.choose(4);
    check("第四项生成了命令", gift != nullptr, 1);
    check("选中以后券还在", bag.find("coffee_ticket") != nullptr, 1);
    Session::runAction(game, *gift);
    check("执行以后券还在", bag.find("coffee_ticket") != nullptr, 0);
    check("再执行一次是否成功", Session::runAction(game, *gift).result.ok, 0);
}

// A16  林  所有组员在相同配置和随机起点下，各自从一局新游戏开始。
void runLesson(const ConfigManager& config, char role) {
    // F26.01  每次练习建立种子为 42 的新局。各人的实验互不干扰，也无需读取玩家存档。
    Random random(42);
    EventBus bus;
    GameContext game(config, random, bus);
    game.initNewGame();
    switch (role) {
        case 'A': lessonA(game); break;
        case 'B': lessonB(game); break;
        case 'C': lessonC(game); break;
        case 'D': lessonD(game); break;
        case 'E': lessonE(game); break;
        default: throw std::runtime_error("请使用 A 到 E 之间的字母。");
    }
}

#ifdef _WIN32
#include <windows.h>
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    // 每次运行只读配置，不访问游戏的进度文件。
    try {
        ConfigManager config("data");
        std::string mode = argc > 1 ? argv[1] : "all";
        if (mode == "all") {
            for (char role = 'A'; role <= 'E'; ++role) runLesson(config, role);
        } else if (mode.size() == 1) {
            char role = mode.front();
            if (role >= 'a' && role <= 'e') role -= 'a' - 'A';
            runLesson(config, role);
        } else {
            throw std::runtime_error("支持 A、B、C、D、E 或 all。");
        }
        std::cout << "\n以上各步均与预期一致。练习不会改动游戏存档。\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "练习停在这里，请核对参数、上面的数值和 data 目录。\n" << error.what() << "\n";
        return 1;
    }
}
