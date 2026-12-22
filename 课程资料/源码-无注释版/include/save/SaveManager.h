#pragma once
#include <memory>
#include <string>
#include <vector>

#include "util/Json.h"

class GameContext;
class ConfigManager;
class EventBus;
class Random;

class SaveManager {
public:
    static constexpr int kAutoSlot = 0;
    static constexpr int kManualSlots = 5;

    explicit SaveManager(std::string dir) : dir_(std::move(dir)) {}

    struct SlotInfo {
        int slot = 0;
        bool exists = false;
        int version = 0;
        std::string summary;
    };

    bool saveGame(int slot, const GameContext& ctx, std::string& err);
    std::unique_ptr<GameContext> loadGame(int slot, const ConfigManager& config,
                                          Random& rng, EventBus& bus, std::string& err);
    bool save(int slot, const Json& data, std::string* err = nullptr);
    Json load(int slot, std::string* err = nullptr);
    bool remove(int slot, std::string* err = nullptr);
    std::vector<SlotInfo> listSlots(const ConfigManager* config = nullptr) const;

private:
    std::string pathFor(int slot) const;
    void ensureDir() const;

    std::string dir_;
};
