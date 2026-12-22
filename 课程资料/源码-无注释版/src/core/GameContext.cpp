#include "core/GameContext.h"

#include "core/ConfigManager.h"
#include "core/DomainEvents.h"
#include "core/EventBus.h"
#include "core/Random.h"
#include "economy/Market.h"
#include "events/Condition.h"
#include "events/EventScheduler.h"
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "stock/StockSystem.h"
#include "time/TimeSystem.h"
#include "util/JsonUtil.h"
#include "util/StringUtils.h"
#include "core/ITimeListener.h"

GameContext::GameContext(const ConfigManager& config, Random& rng, EventBus& bus)
    : config(config), rng(rng), bus(bus) {
    player = std::make_unique<Player>(config);
    market = std::make_unique<Market>(config, rng);
    time = std::make_unique<TimeSystem>(config);
    events = std::make_unique<EventScheduler>(config, rng);
    flags = std::make_unique<StoryFlags>();
    npcs = std::make_unique<NpcSystem>(config);
    trade = std::make_unique<TradeSystem>(config);
    stock = std::make_unique<StockSystem>(config, rng);

    events->buildFromConfig();

    wireSubscriptions();
}

GameContext::~GameContext() {
    for (const std::uint64_t id : subscriptionIds_) bus.unsubscribe(id);
    subscriptionIds_.clear();
}

bool GameContext::hasEnded() const {
    return time->isSemesterOver() || flags->has("bankrupt") || flags->has("sudden_death");
}

bool GameContext::isBankrupt() const {
    return player->wallet().get() < -config.balance().bankruptcyDebt;
}

void GameContext::updateBankruptcyFlag() {
    if (isBankrupt()) flags->set("bankrupt");
    if (player->energy().max() <= 0) flags->set("sudden_death");
}

bool GameContext::handleFaintAndAdvance(std::string& appendMsg) {
    if (time->hour() < TimeSystem::kCurfewHour) return false;

    const BalanceDef& b = config.balance();
    const int fee = std::clamp(player->wallet().get(), 0, b.faintHospitalFee);
    if (fee > 0) player->wallet().spend(fee);
    player->energy().reduceMax(b.faintMaxStaminaLoss);
    const bool weekAdvanced = time->advanceDay();
    locationId = "dorm";
    updateBankruptcyFlag();
    handleNewDay();
    appendMsg += "\n【昏迷】凌晨 2 点，你眼前一黑倒在原地……醒来时已躺在校医院"
                 "（诊疗费 -¥" + std::to_string(fee) +
                 "，体力上限 -" + std::to_string(b.faintMaxStaminaLoss) + "）";
    return weekAdvanced;
}

void GameContext::handleNewDay() {
    if (hasEnded()) return;
    time->setWeather(rng.chance(config.balance().rainChance) ? 1 : 0);
    ITimeListener& marketListener = *market;
    marketListener.onDayTick();
    market->applyWeather(time->weather());
    stock->onNewDay(*this);
}

std::vector<std::string> GameContext::checkAchievements() {
    std::vector<std::string> newly;
    for (const auto& a : config.achievements()) {
        const std::string flag = "ach_" + a.id;
        if (flags->has(flag)) continue;
        bool all = true;
        for (const auto& cj : a.conditions) {
            auto cond = ConditionFactory::create(cj);
            if (!cond->test(*this)) { all = false; break; }
        }
        if (all) {
            flags->set(flag);
            newly.push_back(a.name);
        }
    }
    return newly;
}

int GameContext::unlockedAchievementCount() const {
    int count = 0;
    for (const auto& a : config.achievements())
        if (flags->has("ach_" + a.id)) ++count;
    return count;
}

bool GameContext::redeemAchievementCode(const std::string& code) {
    if (strutil::toLower(strutil::trim(code)) != "shuall") return false;
    for (const auto& a : config.achievements()) flags->set("ach_" + a.id);
    return true;
}

void GameContext::wireSubscriptions() {
    Player* p = player.get();
    subscriptionIds_.push_back(
        bus.subscribe<TradeCompletedEvent>([p](const TradeCompletedEvent& e) {
            p->onTradeCompleted(e);
        }));
}

void GameContext::initNewGame() {
    player->wallet().add(config.balance().startMoney);
    market->syncWeek(1);
    market->onWeekStart();
    market->onDayTick();
    market->rollRumor();
    rumors = market->rumorTexts();
    bus.publish(WeekStartedEvent{1});
}

Json GameContext::toJson() const {
    return Json{
        {"meta", Json{{"location", locationId}, {"rumors", rumors}}},
        {"player", player->toJson()},
        {"market", market->toJson()},
        {"stock", stock->toJson()},
        {"time", time->toJson()},
        {"events", events->toJson()},
        {"flags", flags->toJson()},
        {"npcs", npcs->toJson()},
    };
}

void GameContext::loadFromJson(const Json& save) {
    if (save.contains("meta")) {
        locationId = ju::getOr<std::string>(save["meta"], "location", locationId);
        if (!config.location(locationId)) locationId = "dorm";
        rumors.clear();
        if (save["meta"].contains("rumors") && save["meta"]["rumors"].is_array())
            for (const auto& r : save["meta"]["rumors"]) rumors.push_back(r.get<std::string>());
    }
    if (save.contains("player")) player->fromJson(save["player"]);
    if (save.contains("market")) market->fromJson(save["market"]);
    if (save.contains("stock")) stock->fromJson(save["stock"]);
    if (save.contains("time")) time->fromJson(save["time"]);
    if (save.contains("events")) events->fromJson(save["events"]);
    if (save.contains("flags")) flags->fromJson(save["flags"]);
    if (save.contains("npcs")) npcs->fromJson(save["npcs"]);
}
