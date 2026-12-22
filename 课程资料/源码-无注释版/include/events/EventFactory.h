#pragma once
#include <memory>
#include <vector>

#include "util/Json.h"

class ConfigManager;
class GameEvent;

class EventFactory {
public:
    static std::vector<std::unique_ptr<GameEvent>> buildAll(const ConfigManager& cfg);

private:
    static std::unique_ptr<GameEvent> create(const Json& e, const ConfigManager& cfg);
};
