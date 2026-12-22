// 功能导读  当前值和上限要分开。消耗时检查是否足够，恢复时受上限限制，熬夜昏迷还可能降低上限。
// 配套文件  include/player/Energy.h
//
// C01  玺  管理钱和体力的边界
// 钱包和体力对象分别封装增减规则。普通消费先检查余额，强制结算有独立路径。体力恢复不能超过当前上限。
// 自测  体力九十八时恢复八点，比较显示值和实际增加量。
#include "player/Energy.h"

#include <algorithm>

#include "core/ConfigManager.h"
#include "util/JsonUtil.h"

EnergySystem::EnergySystem(const ConfigManager& cfg)
    : baseMax_(cfg.balance().staminaMax), max_(baseMax_),
      lowThreshold_(cfg.balance().staminaLowThreshold),
      stamina_(cfg.balance().staminaMax) {}

bool EnergySystem::isLow() const {
    return stamina_ < lowThreshold_;
}

bool EnergySystem::spend(int cost) {
    // 体力也会先检查够不够。不够就拒绝，不会继续扣。
    if (cost < 0 || stamina_ < cost) return false;
    stamina_ -= cost;
    return true;
}

void EnergySystem::add(int amount) {
    if (amount <= 0) return;
    stamina_ = std::min(max_, stamina_ + amount);
}

Json EnergySystem::toJson() const {
    return Json{{"stamina", stamina_}, {"max", max_}};
}

void EnergySystem::fromJson(const Json& j) {
    // 先读回本周的体力上限。比如上限已经从 100 降到 85，读档后仍是 85。
    max_ = std::clamp(ju::getOr(j, "max", baseMax_), 0, baseMax_);
    stamina_ = ju::getOr(j, "stamina", stamina_);
    stamina_ = std::clamp(stamina_, 0, max_);
}
