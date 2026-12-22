#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "util/Json.h"

class Player;
class Market;
class TimeSystem;
class EventScheduler;
class StoryFlags;
class NpcSystem;
class TradeSystem;
class StockSystem;
class EventBus;
class Random;
class ConfigManager;

class GameContext {
public:
    GameContext(const ConfigManager& config, Random& rng, EventBus& bus);
    ~GameContext();
    GameContext(const GameContext&) = delete;
    GameContext& operator=(const GameContext&) = delete;

    void initNewGame();

    Json toJson() const;
    void loadFromJson(const Json& save);

    const ConfigManager& config;
    Random& rng;
    EventBus& bus;

    std::unique_ptr<Player> player;
    std::unique_ptr<Market> market;
    std::unique_ptr<TimeSystem> time;
    std::unique_ptr<EventScheduler> events;
    std::unique_ptr<StoryFlags> flags;
    std::unique_ptr<NpcSystem> npcs;
    std::unique_ptr<TradeSystem> trade;
    std::unique_ptr<StockSystem> stock;

    std::string locationId = "dorm";
    std::vector<std::string> rumors;
    std::string lastFeedback;

    bool hasEnded() const;
    bool isBankrupt() const;
    void updateBankruptcyFlag();

    bool handleFaintAndAdvance(std::string& appendMsg);

    void handleNewDay();

    std::vector<std::string> checkAchievements();
    int unlockedAchievementCount() const;
    bool redeemAchievementCode(const std::string& code);

private:
    void wireSubscriptions();
    std::vector<std::uint64_t> subscriptionIds_;
};
