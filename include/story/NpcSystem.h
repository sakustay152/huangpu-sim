#pragma once
// ============================================================
// [story/NpcSystem] NPC 与好感（组员 D 主责；A 集成最小版）
// 分工 3.5：好感门槛 30/60/80 解锁渠道（情报/折扣/内部票）。
// 好感增减只能走 addAffinity（clamp 0~100）。
// ============================================================
#include <map>
#include <string>

#include "core/ISaveable.h"

class ConfigManager;

class NpcSystem : public ISaveable {
public:
    explicit NpcSystem(const ConfigManager& cfg);

    int affinity(const std::string& npcId) const;
    void addAffinity(const std::string& npcId, int delta);
    bool atLeast(const std::string& npcId, int v) const { return affinity(npcId) >= v; }

    // 记录本周与某 NPC 社交过（好感衰减判定用；day ≥0 时同时记录"当天已聊"，社交疲劳判定用）
    void markSocial(const std::string& npcId, int week, int day = -1);
    // R5：今天（week+day）是否已与该 NPC 社交过 —— 第二次好感收益减半
    bool socializedToday(const std::string& npcId, int week, int day) const;

    // R6：NPC 生日教学周（由 id 确定性散列到 1..16 教学周，存档无关）
    static int birthWeek(const std::string& npcId);

    // 周结算：上周未互动的 NPC 好感自然衰减（clamp 0）
    void applyWeeklyDecay(int decay, int settledWeek);

    // 全 NPC 里最高的好感（结局判定用）
    int maxAffinity() const;
    static std::string unlockHint(const std::string& id, int before, int after);

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const ConfigManager& cfg_;
    std::map<std::string, int> affinity_;
    std::map<std::string, int> lastSocialWeek_; // npcId → 最近社交的周次
    std::map<std::string, int> lastSocialDay_;  // npcId → 最近社交的日次（0=周一…6=周日）
};
