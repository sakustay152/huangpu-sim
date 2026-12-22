// 功能导读  runOne 管一局，runGames 重复建局，writeCsv 保存结果。每局重建对局对象可以隔离上一次的状态。
// 配套文件  src/simulate/SimulationRunner.cpp
//
// A14  林  从一次模拟生成整学期记录
// 给策略相同的一组种子，每局独立初始化。期末汇总现金、背包估值、成绩和不同事件的作答数。
// 自测  按策略和种子查一行记录，确认现金加背包估值才是这里比较的总资产。
#pragma once
// ============================================================
// [simulate/SimulationRunner] headless 模拟器（组长 A）
// 分工 5：game --simulate 1000 --seed 42 --strategy mixed，
// 不开窗口直接跑批，输出 CSV（结局分布、平均资产、策略对比）。
// 用途：① 报告"结果分析"的真实数据；② 找 dominant strategy；③ 平衡校准。
// ============================================================
#include <string>
#include <vector>

class ConfigManager;

struct SimGameResult {
    std::uint64_t seed = 0;
    std::string strategy;
    std::string endingId;
    // 每一局结果里都有一个位置记录最后剩余的现金。
    int finalCash = 0;      // 期末现金
    int portfolioValue = 0; // 期末库存估值
    int studyScore = 0;
    int maxAffinity = 0;
    bool failed = false;    // 是否挂科
    int fixedSeen = 0, randomSeen = 0, npcSeen = 0; // 不同事件数，同一事件重复出现只计一次
    int minMoney = 0;       // 全程最低现金（破产观察）
};

class SimulationRunner {
public:
    explicit SimulationRunner(const ConfigManager& cfg) : cfg_(cfg) {}

    // 从 seed0 开始连跑 count 局（第 i 局种子 = seed0 + i，可复现）
    std::vector<SimGameResult> runGames(const std::string& strategyName,
                                        std::uint64_t seed0, int count);

    static void writeCsv(const std::string& path, const std::vector<SimGameResult>& results);
    static void printSummary(const std::vector<SimGameResult>& results);

private:
    SimGameResult runOne(const std::string& strategyName, std::uint64_t seed);

    const ConfigManager& cfg_;
};
