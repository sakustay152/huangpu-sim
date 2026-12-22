#pragma once
#include <string>
#include <vector>

class ConfigManager;

struct SimGameResult {
    std::uint64_t seed = 0;
    std::string strategy;
    std::string endingId;
    int finalCash = 0;
    int portfolioValue = 0;
    int studyScore = 0;
    int maxAffinity = 0;
    bool failed = false;
    int fixedSeen = 0, randomSeen = 0, npcSeen = 0;
    int minMoney = 0;
};

class SimulationRunner {
public:
    explicit SimulationRunner(const ConfigManager& cfg) : cfg_(cfg) {}

    std::vector<SimGameResult> runGames(const std::string& strategyName,
                                        std::uint64_t seed0, int count);

    static void writeCsv(const std::string& path, const std::vector<SimGameResult>& results);
    static void printSummary(const std::vector<SimGameResult>& results);

private:
    SimGameResult runOne(const std::string& strategyName, std::uint64_t seed);

    const ConfigManager& cfg_;
};
