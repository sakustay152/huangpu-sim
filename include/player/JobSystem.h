// 功能导读  按地点找工资区间，依次看学长好感和开工体力。工作命令还负责推进时间并处理额外小费。
// 配套文件  src/player/JobSystem.cpp
//
// C07  玺  让工作与学习各自处理条件
// 工作按地点、人物好感与体力结算报酬，学习记录平时分与本周投入。周末再处理学习衰减和考试结果。
// 自测  把有自习和无自习的两周并排，对照结算前后的分数。
#pragma once
// ============================================================
// [player/JobSystem] 打工（组员 C）
// 分工 7.4：3 种岗位，收益/体力不同；学长好感 ≥30 日薪 +20%。
// 规则：体力不足不禁止打工，只按 lowEnergyPayRate 减收益（避免 Bot 卡死）。
// ============================================================
#include <string>

class ConfigManager;
class GameContext;

struct JobResult {
    bool ok = true;
    std::string jobName;
    int pay = 0;
    int staminaCost = 0;
    // lowEnergy 是一个只能回答是或否的标记。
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
