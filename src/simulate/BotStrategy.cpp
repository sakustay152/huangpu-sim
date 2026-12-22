// 功能导读  同一个 takeTurn 接口由不同策略实现。找到它们共同使用的 runCommand，就能跟回玩家也会用到的行动流程。
// 跨文件追踪  F25。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/simulate/BotStrategy.h
//
// A13  林  让模拟器重复执行同样的行动
// 不同策略从同一份对局读取可选行动。卖空物品可能改变背包列表，因此先复制待处理清单，再逐件成交。
// 自测  假设有两种物品，卖完第一种后检查第二种是否仍被处理。
#include "simulate/BotStrategy.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <vector>

#include "actions/Commands.h"
#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "core/IEffect.h"
#include "core/Session.h"
#include "economy/Market.h"
#include "events/GameEvent.h"
#include "player/Inventory.h"
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "story/NpcSystem.h"
#include "time/TimeSystem.h"

namespace {

// 简单解析器：选"估算现金收益最大"的选项（IEffect::estimateMoneyDelta 多态求和）
class SimResolver : public IChoiceResolver {
public:
    int chooseChoice(const GameEvent& ev, const GameContext&) const override {
        // 暂时选第一个答案。C++ 里第一项的编号是 0。
        int best = 0;
        long long bestValue = std::numeric_limits<long long>::min();
        // 从第一项开始，每次看一个答案。
        for (std::size_t i = 0; i < ev.choices.size(); ++i) {
            long long income = 0;
            for (const auto& effect : ev.choices[i].effects) income += effect->estimateMoneyDelta();
            // 只有这次估算的钱更多，才换成新答案。等于原来的数就不换。
            if (income > bestValue) {
                bestValue = income;
                // 记住这个答案的位置。
                best = static_cast<int>(i);
            }
        }
        // 全看完后交回选中的位置。
        return best;
    }
};

// 三个策略共用同一个事件选择器。返回值供模拟循环判断是否连续卡住。
// F25.05  自动选择出的普通命令也交给 Session。可以与窗口入口比较，看看两者如何复用同一套执行规则。
bool runCommand(GameContext& ctx, const ICommand& command) {
    const auto out = Session::runAction(ctx, command);
    if (out.event) {
        const int answer = defaultResolver().chooseChoice(*out.event, ctx);
        Session::applyChoice(ctx, *out.event, answer);
    }
    return out.result.ok && out.result.consumedTime;
}

// 走路和到达后的行动各占一步。例如人还在食堂，这一步只移动。
bool actAt(GameContext& ctx, const std::string& place, const ICommand& command) {
    // 在食堂时，这一步只能先移动到宿舍。下次再轮到电脑，才可以睡觉。
    if (ctx.locationId != place) return runCommand(ctx, MoveCommand(place));
    return runCommand(ctx, command);
}

bool botSocialize(GameContext& ctx, const std::string& npcId) {
    const auto topic = ctx.npcs->drawTopic(npcId, ctx.rng);
    for (const auto& choice : topic.choices) {
        if (choice.delta > 0)
            return runCommand(ctx, SocialPickCommand(npcId, choice.text, choice.delta, choice.reply));
    }
    return false;
}

// 再比较每一摞货的总利润。空字符串表示没有值得专程去卖的货。
std::string saleDestination(const GameContext& ctx) {
    int bestProfit = 0;
    std::string destination;
    for (const auto& item : ctx.player->inventory().items()) {
        const auto [price, place] = ctx.trade->bestSale(ctx, item.goodsId);
        const int profit = (price - static_cast<int>(item.avgCost)) * item.qty;
        if (profit > bestProfit) {
            bestProfit = profit;
            destination = place;
        }
    }
    return destination;
}

bool sellOrTravel(GameContext& ctx, const std::string& destination) {
    if (ctx.locationId != destination) return runCommand(ctx, MoveCommand(destination));

    // 卖完一摞会从背包删掉它。遍历副本，下一摞才不会被跳过。
    const auto items = ctx.player->inventory().items();
    for (const auto& item : items) {
        if (ctx.trade->bestSale(ctx, item.goodsId).place == destination)
            ctx.trade->sell(ctx, item.goodsId, item.qty);
    }
    return false; // 直接成交已扣游戏时间，模拟循环沿用原来的直接交易标记。
}

enum class Style { Trader, Mixed };

struct BuyPlan {
    const GoodsDef* goods = nullptr;
    std::string place;
    int price = 0;
    int profitPerSlot = -1;
    bool worthBuying = false;
    bool hasOpportunity = false; // 混合策略决定是否先聊天时，关心任意一笔达标的交易。
};

BuyPlan planPurchase(const GameContext& ctx, Style style) {
    BuyPlan best;
    const bool mixed = style == Style::Mixed;
    const double threshold = mixed ? 0.13 : 0.12;
    for (const auto& goods : ctx.config.goods()) {
        if (!ctx.player->inventory().canFit(1, goods.slots)) continue;
        const auto [sellPrice, sellPlace] = ctx.trade->bestSale(ctx, goods.id);
        for (const auto& place : goods.soldAt) {
            if (ctx.market->quotaLeft(place, goods.id) <= 0) continue;
            const int price = ctx.trade->buyUnitPrice(ctx, place, goods.id);
            const int profit = sellPrice - price;
            const bool differentPlace = !sellPlace.empty() && place != sellPlace;
            const bool qualifies = differentPlace && price > 0 &&
                                   static_cast<double>(profit) / price > threshold;
            if (qualifies) best.hasOpportunity = true;

            // 混合策略先排除原地倒手。倒卖策略先排名，再检查最优项能否跨地点卖。
            if (mixed && (!differentPlace || sellPlace == "?")) continue;
            if (!mixed && profit <= 0) continue;
            const int perSlot = profit / goods.slots;
            if (perSlot <= best.profitPerSlot) continue;
            best.goods = &goods;
            best.place = place;
            best.price = price;
            best.profitPerSlot = perSlot;
            best.worthBuying = qualifies;
        }
    }
    return best;
}

bool buyOrWork(GameContext& ctx, const BuyPlan& plan) {
    if (!plan.worthBuying) return runCommand(ctx, WorkCommand());
    if (ctx.locationId != plan.place) return runCommand(ctx, MoveCommand(plan.place));

    // 预算、背包和限购同时约束数量，取最小值。这里按单件原价预留预算。
    const int affordable = ctx.player->wallet().get() / plan.price;
    const int fit = ctx.player->inventory().freeSlots() / plan.goods->slots;
    const int left = ctx.market->quotaLeft(plan.place, plan.goods->id);
    // 只能付 4 件的钱，背包放得下 3 件，商店只卖 2 件。min 取最小的数，计划买 2 件。
    const int quantity = std::min({left, affordable, fit});
    if (quantity > 0) ctx.trade->buy(ctx, plan.goods->id, quantity);
    return false;
}

// 打工和混合策略都在第 6 周开始检查本周是否学过，目标分数不同。
bool needsStudy(const GameContext& ctx, int minimum, int weeklyTarget) {
    const int score = ctx.player->studyScore();
    if (score < minimum) return true;
    return ctx.time->week() >= 6 && !ctx.time->studiedThisWeek() && score < weeklyTarget;
}

class WorkerBot : public BotStrategy {
public:
    std::string name() const override { return "worker"; }
    bool takeTurn(GameContext& ctx) override {
        if (!ctx.time->canAct()) return false;
        // 现在看打工策略。到 23 点，电脑想在宿舍睡觉。先找 actAt 这个名字。
        if (ctx.time->hour() >= 23) return actAt(ctx, "dorm", SleepCommand());
        if (needsStudy(ctx, 62, 70)) return actAt(ctx, "library", StudyCommand());
        return runCommand(ctx, WorkCommand());
    }
};

class TraderBot : public BotStrategy {
public:
    std::string name() const override { return "trader"; }
    bool takeTurn(GameContext& ctx) override {
        if (!ctx.time->canAct()) return false;
        if (ctx.time->hour() >= 23) return actAt(ctx, "dorm", SleepCommand());
        if (ctx.time->week() >= 5 && ctx.player->studyScore() < 58)
            return actAt(ctx, "library", StudyCommand());

        const auto destination = saleDestination(ctx);
        // 换成倒卖策略。找到了值得去的卖货地点，就调用 sellOrTravel。
        if (!destination.empty()) return sellOrTravel(ctx, destination);
        return buyOrWork(ctx, planPurchase(ctx, Style::Trader));
    }
};

// A14  林  从一次模拟生成整学期记录
// 给策略相同的一组种子，每局独立初始化。期末汇总现金、背包估值、成绩和不同事件的作答数。
// 自测  按策略和种子查一行记录，确认现金加背包估值才是这里比较的总资产。
class MixedBot : public BotStrategy {
public:
    std::string name() const override { return "mixed"; }
    bool takeTurn(GameContext& ctx) override {
        // 混合策略先检查能不能行动。不能就交回 false。
        if (!ctx.time->canAct()) return false;
        // 已经到 23 点就先回宿舍。人在宿舍时，才会直接睡觉。
        if (ctx.time->hour() >= 23) return actAt(ctx, "dorm", SleepCommand());
        if (needsStudy(ctx, 70, 74)) return actAt(ctx, "library", StudyCommand());

        const auto destination = saleDestination(ctx);
        // 和倒卖策略一样，先看背包里有没有值得卖的货。两种策略都调用 sellOrTravel。
        if (!destination.empty()) return sellOrTravel(ctx, destination);

        // 好感低于 60 优先找朋友。60 到 79 之间，没遇到好买卖才聊天。
        const auto plan = planPurchase(ctx, Style::Mixed);
        const int affinity = ctx.npcs->maxAffinity();
        const auto* here = ctx.config.location(ctx.locationId);
        // 好感是 55，先找朋友。好感是 70，要看有没有合适的买卖。好感达到 80，跳过这段。
        if (affinity < 60 || (affinity < 80 && !plan.hasOpportunity)) {
            if (here && !here->npcId.empty()) return botSocialize(ctx, here->npcId);
            if (affinity < 60) return runCommand(ctx, MoveCommand("dorm"));
        }
        if (ctx.player->wallet().get() < 1200) return runCommand(ctx, WorkCommand());
        // 把进货计划交给 buyOrWork。和倒卖策略共用同一段购买代码。
        return buyOrWork(ctx, plan);
    }
};

} // namespace

const IChoiceResolver& defaultResolver() {
    static SimResolver r;
    return r;
}

std::unique_ptr<BotStrategy> makeStrategy(const std::string& name) {
    if (name == "trader") return std::make_unique<TraderBot>();
    if (name == "worker") return std::make_unique<WorkerBot>();
    if (name == "mixed") return std::make_unique<MixedBot>();
    throw std::runtime_error("未知策略: " + name + "（可选 trader/worker/mixed）");
}
