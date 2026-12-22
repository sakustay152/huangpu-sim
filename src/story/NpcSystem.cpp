// 功能导读  同学编号是几张记录表的共同键。抽题用好感和上次题号，重复互动要比较周和日，周末衰减只看周。
// 跨文件追踪  F01、F02、F12。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/story/NpcSystem.h
//
// D07  昀  按好感筛选当天话题
// 先过滤未解锁的话题，尽量避开上一道题，再把当次选项作为整体打乱。记录互动日期，周结算时据此判断是否衰减。
// 自测  同一天重复聊天，再比较整周没有互动时的好感。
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
    // F02.03  遍历话题池，跳过好感不够的题，再排除上次抽过的题。候选列表存下标，题库保持原样。
    for (size_t i=0; i<pool->topics.size(); ++i) {
        if (score < pool->topics[i].minAffinity) continue;
        if (previous != lastTopic_.end() && previous->second == i) continue;
        candidates.push_back(i);
    }
    // F02.04  只解锁了一题时，候选列表可能为空。上次那题仍满足门槛才允许重用，否则返回空话题。
    if (candidates.empty()) {
        if (previous == lastTopic_.end() || score < pool->topics[previous->second].minAffinity)
            return {};
        candidates.push_back(previous->second);
    }
    const size_t index = rng.pick(candidates);
    lastTopic_[npcId] = index;
    // F02.05  复制选中的题，再交换整条选项。每条都带文字、分值和回复，三者一起移动。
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

// clamp 把结果限制在闭区间内。99 加 8 只到 100，2 减 5 则停在 0。
void NpcSystem::addAffinity(const std::string& npcId, int delta) {
    // score 是这个人物好感格子的另一个名字。改 score 就会改到人物记录。
    int& score = affinity_[npcId];  // score 就是这位同学的那一格，赋值会直接改记录。
    // 先用更宽的整数相加，再限制范围，极大的变化量也不会让结果绕回负数。
    const long long sum = static_cast<long long>(score) + delta;
    // clamp 把 107 限制到 100 再写回。若结果低于 0，就只会写回 0。
    // F01.10  举例，原来 99，礼物配置加 8。写回时上限是 100，所以界面应报告实际只增加 1。
    score = static_cast<int>(std::clamp(sum, 0LL, 100LL));
// 右花括号表示这次修改已经结束。请说出实际增加的点数。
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
        // F12.06  本周没有互动记录的同学才会衰减。记录较早或从未记录都算缺席，结果最低是零。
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
    // 存档保留三个旧字段。空记录也写成空对象，之前的存档仍能读。
    return Json{{"affinity", affinity_}, {"lastSocialWeek", lastSocialWeek_},
                {"lastSocialDay", lastSocialDay_}};
}

void NpcSystem::fromJson(const Json& j) {
    if (!j.contains("affinity") || !j["affinity"].is_object()) return;
    lastTopic_.clear();
    lastSocialWeek_.clear();
    lastSocialDay_.clear();

    // 三张表的读取规则相同。缺少互动日期的老存档仍可用，未知人物不会加入本局。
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
