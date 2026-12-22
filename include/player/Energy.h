// 功能导读  当前值和上限要分开。消耗时检查是否足够，恢复时受上限限制，熬夜昏迷还可能降低上限。
// 配套文件  src/player/Energy.cpp
//
// C01  玺  管理钱和体力的边界
// 钱包和体力对象分别封装增减规则。普通消费先检查余额，强制结算有独立路径。体力恢复不能超过当前上限。
// 自测  体力九十八时恢复八点，比较显示值和实际增加量。
#pragma once
// ============================================================
// [player/Energy] 体力系统（组员 C 主责的 EnergySystem 轻量回归版）
// 分工 3.2 的"可砍项"在炒股功能上线后回归：盯盘消耗体力，
// 休息恢复，每周结算小幅回血；低体力时炒股更容易被割。
// ============================================================
#include "core/ISaveable.h"
#include "util/Json.h"

class ConfigManager;

class EnergySystem : public ISaveable {
public:
    explicit EnergySystem(const ConfigManager& cfg);

    // 用 get 可以查看体力。体力和钱包分别记录。
    int get() const { return stamina_; }
    int max() const { return max_; }
    bool isLow() const;    // 低于阈值（炒股失败概率上升）

    // 消耗体力：不足返回 false 且不扣
    bool spend(int cost);
    void add(int amount);      // 恢复，clamp 到 [0, max]
    void restoreFull() { stamina_ = max_; }

    // 昏迷惩罚：削减体力上限（当前体力随之钳制）；归 0 触发猝死结局
    void reduceMax(int amount) {
        max_ -= amount;
        if (max_ < 0) max_ = 0;
        if (stamina_ > max_) stamina_ = max_;
    }

    // 周结算：上限恢复到基准（清除昏迷扣减），当前体力钳制
    void restoreMax(int baseMax) {
        max_ = baseMax;
        if (stamina_ > max_) stamina_ = max_;
    }

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const int baseMax_; // 初始体力上限，读档时校验保存的上限
    int max_;
    int lowThreshold_;
    int stamina_;
};
