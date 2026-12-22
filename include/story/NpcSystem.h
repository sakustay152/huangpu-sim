// 功能导读  同学编号是几张记录表的共同键。抽题用好感和上次题号，重复互动要比较周和日，周末衰减只看周。
// 配套文件  src/story/NpcSystem.cpp
//
// D07  昀  按好感筛选当天话题
// 先过滤未解锁的话题，尽量避开上一道题，再把当次选项作为整体打乱。记录互动日期，周结算时据此判断是否衰减。
// 自测  同一天重复聊天，再比较整周没有互动时的好感。
#pragma once
// ============================================================
// [story/NpcSystem] NPC 与好感（组员 D 主责；A 集成最小版）
// 人物按当前好感提供话题，按键与点击共用同一套抽取与反馈规则。
// 好感增减只能走 addAffinity（clamp 0~100）。
// ============================================================
#include <map>
#include <string>

#include "core/ISaveable.h"

class ConfigManager;
class Random;
struct SocialTopic;

class NpcSystem : public ISaveable {
public:
    explicit NpcSystem(const ConfigManager& cfg);

    SocialTopic drawTopic(const std::string& npcId, Random& rng);
    std::string affinityReport(const std::string& npcId, int before) const;
    int affinity(const std::string& npcId) const;
    // addAffinity 接受两个信息。给谁改，以及要改多少。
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

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const ConfigManager& cfg_;
    std::map<std::string, int> affinity_;
    std::map<std::string, size_t> lastTopic_; // 会话内避免紧邻重复，不写入旧存档
    std::map<std::string, int> lastSocialWeek_; // npcId → 最近社交的周次
    std::map<std::string, int> lastSocialDay_;  // npcId → 最近社交的日次（0=周一…6=周日）
};
