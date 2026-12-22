#pragma once
#include <string>

class ConfigManager;
class GameContext;

struct JobResult {
    bool ok = true;
    std::string jobName;
    int pay = 0;
    int staminaCost = 0;
    bool lowEnergy = false;
    std::string msg;
};

class JobSystem {
public:
    explicit JobSystem(const ConfigManager& cfg) : cfg_(cfg) {}
    JobResult work(GameContext& ctx) const;

private:
    const ConfigManager& cfg_;
};
