#include "story/NpcSystem.h"

#include <algorithm>
#include <functional>
#include <cmath>
#include "core/Random.h"

#include "core/ConfigManager.h"
#include "util/JsonUtil.h"

NpcSystem::NpcSystem(const ConfigManager& cfg) : cfg_(cfg) {
    for (const auto& n : cfg.npcs()) affinity_[n.id] = 0;
}

SocialTopic NpcSystem::drawTopic(const std::string& npcId, Random& rng) {
    const auto* pool = cfg_.socialPool(npcId);
    if (!pool) return {};
    const auto previous = lastTopic_.find(npcId);
    std::vector<size_t> candidates;
    const int score = affinity(npcId);
    for (size_t i=0; i<pool->topics.size(); ++i) {
        if (score < pool->topics[i].minAffinity) continue;
        if (previous != lastTopic_.end() && previous->second == i) continue;
        candidates.push_back(i);
    }
    if (candidates.empty()) {
        if (previous == lastTopic_.end() || score < pool->topics[previous->second].minAffinity)
            return {};
        candidates.push_back(previous->second);
    }
    const size_t index = rng.pick(candidates);
    lastTopic_[npcId] = index;
    SocialTopic topic = pool->topics[index];
    for (size_t n=topic.choices.size(); n>1; --n)
        std::swap(topic.choices[n-1], topic.choices[rng.next()%n]);
    return topic;
}

std::string NpcSystem::affinityReport(const std::string& id, int before) const {
    const int now = affinity(id);
    const int diff = now - before;
    std::string msg = diff == 0 ? "好感不变（" + std::to_string(now) + "）" :
        std::string("好感 ") + (diff > 0 ? "+" : "") + std::to_string(diff) +
        "（" + std::to_string(before) + " → " + std::to_string(now) + "）";
    auto reached = [&](int limit) { return before < limit && now >= limit; };
    if (reached(20) || reached(50)) msg += "  你们又有了新话题。";
    if (id=="senior" && reached(30))
        msg += "  陈默帮你牵了线，打工日薪提高 " +
               std::to_string(std::lround((cfg_.balance().seniorWorkBonus-1)*100)) + "%。";
    if (id=="senior" && reached(40)) msg += "  在图书馆可能遇到「学长的资料柜」。";
    if (id=="roommate" && reached(30)) msg += "  阿灿有了难处，可能会来找你。";
    if (id=="roommate" && reached(50)) msg += "  回宿舍有机会听阿灿说说心里话。";
    if (id=="roommate" && reached(60)) msg += "  周结算时，阿灿会多打听一条消息。";
    if (id=="xuejie" && reached(60)) msg += "  去活动中心，有机会聊到演出内部票。";
    if (reached(80)) msg += "  周末有机会收到回礼。";
    return msg;
}

int NpcSystem::affinity(const std::string& npcId) const {
    auto it = affinity_.find(npcId);
    return it == affinity_.end() ? 0 : it->second;
}

void NpcSystem::addAffinity(const std::string& npcId, int delta) {
    int& score = affinity_[npcId];
    const long long sum = static_cast<long long>(score) + delta;
    score = static_cast<int>(std::clamp(sum, 0LL, 100LL));
}

void NpcSystem::markSocial(const std::string& npcId, int week, int day) {
    lastSocialWeek_[npcId] = week;
    if (day >= 0) lastSocialDay_[npcId] = day;
}

bool NpcSystem::socializedToday(const std::string& npcId, int week, int day) const {
    auto itW = lastSocialWeek_.find(npcId);
    if (itW == lastSocialWeek_.end() || itW->second != week) return false;
    auto itD = lastSocialDay_.find(npcId);
    return itD != lastSocialDay_.end() && itD->second == day;
}

int NpcSystem::birthWeek(const std::string& npcId) {
    return static_cast<int>(std::hash<std::string>{}(npcId) % 16) + 1;
}

void NpcSystem::applyWeeklyDecay(int decay, int settledWeek) {
    if (decay <= 0) return;
    for (auto& [id, v] : affinity_) {
        auto it = lastSocialWeek_.find(id);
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
    return Json{{"affinity", affinity_}, {"lastSocialWeek", lastSocialWeek_},
                {"lastSocialDay", lastSocialDay_}};
}

void NpcSystem::fromJson(const Json& j) {
    if (!j.contains("affinity") || !j["affinity"].is_object()) return;
    lastTopic_.clear();
    lastSocialWeek_.clear();
    lastSocialDay_.clear();

    auto readTable = [&](const char* key, std::map<std::string, int>& target) {
        if (!j.contains(key) || !j.at(key).is_object()) return;
        const auto& table = j.at(key);
        for (const auto& npc : cfg_.npcs()) {
            if (table.contains(npc.id)) target[npc.id] = table.at(npc.id).get<int>();
        }
    };
    readTable("affinity", affinity_);
    readTable("lastSocialWeek", lastSocialWeek_);
    readTable("lastSocialDay", lastSocialDay_);
}
