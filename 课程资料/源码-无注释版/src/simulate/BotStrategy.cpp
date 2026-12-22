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
class SimResolver : public IChoiceResolver {
public:
    int chooseChoice(const GameEvent& ev, const GameContext&) const override {
        int best = 0;
        long long bestValue = std::numeric_limits<long long>::min();
        for (std::size_t i = 0; i < ev.choices.size(); ++i) {
            long long income = 0;
            for (const auto& effect : ev.choices[i].effects) income += effect->estimateMoneyDelta();
            if (income > bestValue) {
                bestValue = income;
                best = static_cast<int>(i);
            }
        }
        return best;
    }
};

bool runCommand(GameContext& ctx, const ICommand& command) {
    const auto out = Session::runAction(ctx, command);
    if (out.event) {
        const int answer = defaultResolver().chooseChoice(*out.event, ctx);
        Session::applyChoice(ctx, *out.event, answer);
    }
    return out.result.ok && out.result.consumedTime;
}

bool actAt(GameContext& ctx, const std::string& place, const ICommand& command) {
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

    const auto items = ctx.player->inventory().items();
    for (const auto& item : items) {
        if (ctx.trade->bestSale(ctx, item.goodsId).place == destination)
            ctx.trade->sell(ctx, item.goodsId, item.qty);
    }
    return false;
}

enum class Style { Trader, Mixed };

struct BuyPlan {
    const GoodsDef* goods = nullptr;
    std::string place;
    int price = 0;
    int profitPerSlot = -1;
    bool worthBuying = false;
    bool hasOpportunity = false;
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

    const int affordable = ctx.player->wallet().get() / plan.price;
    const int fit = ctx.player->inventory().freeSlots() / plan.goods->slots;
    const int left = ctx.market->quotaLeft(plan.place, plan.goods->id);
    const int quantity = std::min({left, affordable, fit});
    if (quantity > 0) ctx.trade->buy(ctx, plan.goods->id, quantity);
    return false;
}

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
        if (!destination.empty()) return sellOrTravel(ctx, destination);
        return buyOrWork(ctx, planPurchase(ctx, Style::Trader));
    }
};

class MixedBot : public BotStrategy {
public:
    std::string name() const override { return "mixed"; }
    bool takeTurn(GameContext& ctx) override {
        if (!ctx.time->canAct()) return false;
        if (ctx.time->hour() >= 23) return actAt(ctx, "dorm", SleepCommand());
        if (needsStudy(ctx, 70, 74)) return actAt(ctx, "library", StudyCommand());

        const auto destination = saleDestination(ctx);
        if (!destination.empty()) return sellOrTravel(ctx, destination);

        const auto plan = planPurchase(ctx, Style::Mixed);
        const int affinity = ctx.npcs->maxAffinity();
        const auto* here = ctx.config.location(ctx.locationId);
        if (affinity < 60 || (affinity < 80 && !plan.hasOpportunity)) {
            if (here && !here->npcId.empty()) return botSocialize(ctx, here->npcId);
            if (affinity < 60) return runCommand(ctx, MoveCommand("dorm"));
        }
        if (ctx.player->wallet().get() < 1200) return runCommand(ctx, WorkCommand());
        return buyOrWork(ctx, plan);
    }
};

}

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
