#include "story/NpcSystem.h"

#include <algorithm>
#include <functional>

#include "core/ConfigManager.h"
#include "util/JsonUtil.h"

NpcSystem::NpcSystem(const ConfigManager& cfg) : cfg_(cfg) {
    for (const auto& n : cfg.npcs()) affinity_[n.id] = 0;
}

int NpcSystem::affinity(const std::string& npcId) const {
    auto it = affinity_.find(npcId);
    return it == affinity_.end() ? 0 : it->second;
}

void NpcSystem::addAffinity(const std::string& npcId, int delta) {
    int& v = affinity_[npcId];
    v += delta;
    if (v < 0) v = 0;
    if (v > 100) v = 100;
}

void NpcSystem::markSocial(const std::string& npcId, int week, int day) {
    lastSocialWeek_[npcId] = week;
    if (day >= 0) lastSocialDay_[npcId] = day;
}

// R5：今天是否已与该 NPC 社交过（第二次收益减半）
bool NpcSystem::socializedToday(const std::string& npcId, int week, int day) const {
    auto itW = lastSocialWeek_.find(npcId);
    if (itW == lastSocialWeek_.end() || itW->second != week) return false;
    auto itD = lastSocialDay_.find(npcId);
    return itD != lastSocialDay_.end() && itD->second == day;
}

// R6：NPC 生日教学周 —— id 确定性散列到 1..16 教学周（每次运行一致）
int NpcSystem::birthWeek(const std::string& npcId) {
    return static_cast<int>(std::hash<std::string>{}(npcId) % 16) + 1;
}

void NpcSystem::applyWeeklyDecay(int decay, int settledWeek) {
    if (decay <= 0) return;
    for (auto& [id, v] : affinity_) {
        auto it = lastSocialWeek_.find(id);
        // 本周（settledWeek）没与该 NPC 社交过 → 好感自然衰减
        if (it == lastSocialWeek_.end() || it->second < settledWeek) {
            v = std::max(0, v - decay);
        }
    }
}

int NpcSystem::maxAffinity() const {
    int best = 0;
    for (const auto& [id, v] : affinity_) best = std::max(best, v);
    return best;
}

Json NpcSystem::toJson() const {
    Json obj = Json::object();
    for (const auto& [id, v] : affinity_) obj[id] = v;
    Json social = Json::object();
    for (const auto& [id, w] : lastSocialWeek_) social[id] = w;
    Json days = Json::object();
    for (const auto& [id, d] : lastSocialDay_) days[id] = d;
    return Json{{"affinity", obj}, {"lastSocialWeek", social}, {"lastSocialDay", days}};
}

void NpcSystem::fromJson(const Json& j) {
    if (!j.contains("affinity") || !j["affinity"].is_object()) return;
    for (auto it = j["affinity"].begin(); it != j["affinity"].end(); ++it) {
        if (affinity_.count(it.key())) affinity_[it.key()] = it.value().get<int>();
    }
    lastSocialWeek_.clear();
    if (j.contains("lastSocialWeek") && j["lastSocialWeek"].is_object())
        for (auto it = j["lastSocialWeek"].begin(); it != j["lastSocialWeek"].end(); ++it)
            if (affinity_.count(it.key())) lastSocialWeek_[it.key()] = it.value().get<int>();
    lastSocialDay_.clear();
    if (j.contains("lastSocialDay") && j["lastSocialDay"].is_object())
        for (auto it = j["lastSocialDay"].begin(); it != j["lastSocialDay"].end(); ++it)
            if (affinity_.count(it.key())) lastSocialDay_[it.key()] = it.value().get<int>();
}

std::string NpcSystem::unlockHint(const std::string& id, int before, int after) {
    if (id == "roommate" && before < 60 && after >= 60)
        return "｜周结算时，阿灿会多发一条行情";
    if (id == "senior" && before < 30 && after >= 30)
        return "｜陈默介绍的兼职有工资加成了";
    return {};
}
