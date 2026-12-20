#include "events/EventScheduler.h"

#include <algorithm>

#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "events/Effect.h"
#include "events/EventFactory.h"
#include "events/GameEvent.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"
#include "util/JsonUtil.h"

EventScheduler::EventScheduler(const ConfigManager& cfg, Random& rng) : cfg_(cfg), rng_(rng) {}

EventScheduler::~EventScheduler() = default;

void EventScheduler::buildFromConfig() {
    all_ = EventFactory::buildAll(cfg_);

    // 组装 NPC 剧情线：同一位 NPC 的多段剧情收进一条 StoryArc，按门槛升序
    arcs_.clear();
    std::map<std::string, std::size_t> arcIndex;
    for (const auto& npc : cfg_.npcs()) {
        arcIndex[npc.id] = arcs_.size();
        arcs_.emplace_back(npc.id, npc.name);
    }
    for (const auto& ev : all_) {
        auto* n = dynamic_cast<const NpcEvent*>(ev.get());
        if (!n) continue;
        auto it = arcIndex.find(n->npcId);
        if (it != arcIndex.end()) arcs_[it->second].addStage(*n);
    }
    arcs_.erase(std::remove_if(arcs_.begin(), arcs_.end(),
                               [](const StoryArc& a) { return a.empty(); }),
                arcs_.end());

    cooldown_.clear();
    scheduled_.clear();
}

std::vector<const GameEvent*> EventScheduler::fixedForWeek(int week, const GameContext& ctx) const {
    std::vector<const GameEvent*> out;
    for (const auto& ev : all_) {
        auto* f = dynamic_cast<const FixedEvent*>(ev.get());
        if (f && f->week == week && ev->canTrigger(ctx)) out.push_back(ev.get());
    }
    return out;
}

const GameEvent* EventScheduler::rollRandom(const GameContext& ctx) {
    // 候选：随机事件 + 条件通过 + 冷却结束
    std::vector<const RandomEvent*> candidates;
    std::vector<int> weights;
    for (const auto& ev : all_) {
        auto* r = dynamic_cast<const RandomEvent*>(ev.get());
        if (!r) continue;
        auto it = cooldown_.find(r->id);
        if (it != cooldown_.end() && it->second > 0) continue;
        if (!r->canTrigger(ctx)) continue;
        candidates.push_back(r);
        weights.push_back(std::max(1, r->weight(ctx)));
    }
    if (candidates.empty()) return nullptr;
    int total = 0;
    for (int w : weights) total += w;
    int roll = rng_.range(1, total);
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        roll -= weights[i];
        if (roll <= 0) return candidates[i];
    }
    return candidates.back();
}

const GameEvent* EventScheduler::rollNpc(const GameContext& ctx) {
    // 每条 StoryArc 给出"当前可触发的下一段"，再在所有线中取门槛最低者
    // （保证"先寒暄、后交心"）。注意：原实现只在 rollRandom 里筛选 RandomEvent，
    // FixedEvent 走 fixedForWeek，NpcEvent 没有任何通路 → 三条 NPC 线永不触发。
    const GameEvent* best = nullptr;
    int bestGate = 0;
    for (const auto& arc : arcs_) {
        auto stage = arc.next(ctx); // canTrigger 内含好感门槛/事件条件/once
        if (!stage) continue;
        if (!best || stage->gate < bestGate) {
            best = stage->event;
            bestGate = stage->gate;
        }
    }
    return best;
}

std::string EventScheduler::storyHint(const std::string& npcId, const GameContext& ctx) const {
    for (const auto& arc : arcs_)
        if (arc.npcId() == npcId) return arc.progress(ctx);
    return {};
}

// 单人的段数表示经历过的对话，接力人数只统计真正答应帮忙的同学。
std::string EventScheduler::relayHint(const GameContext& ctx) const {
    std::string names;
    int ready = 0, total = 0;
    for (const auto& npc : cfg_.npcs()) {
        if (npc.memoryFlag.empty()) continue;
        ++total;
        if (!ctx.flags->has(npc.memoryFlag)) continue;
        if (ready > 0) names += "、";
        ++ready;
        names += npc.name;
    }
    if (!total) return {};
    return "泮池旧书接力 " + std::to_string(ready) + "/" + std::to_string(total) +
           (ready ? " · 已加入：" + names : " · 找到旧书箱、旁注和借书卡，期末别挂科");
}

void EventScheduler::markTriggered(const GameEvent& ev) {
    auto* r = dynamic_cast<const RandomEvent*>(&ev);
    if (r && r->cooldownWeeks > 0) cooldown_[r->id] = r->cooldownWeeks + 1; // 本周结算时递减一次
}

void EventScheduler::scheduleEffect(int dueWeek, Json effectJson) {
    scheduled_.emplace_back(dueWeek, std::move(effectJson));
}

std::vector<std::string> EventScheduler::applyDueEffects(GameContext& ctx) {
    // 周结算发生在周翻转之后：正在结算的是 time->settledWeek()
    int now = ctx.time->settledWeek();
    std::vector<std::string> messages;
    // 执行效果可能再次排期，先分离本轮任务，避免向正在遍历的 vector 追加。
    decltype(scheduled_) pending;
    pending.swap(scheduled_);
    for (auto& task : pending) {
        if (task.first > now) {
            scheduled_.push_back(std::move(task));
            continue;
        }
        auto eff = EffectFactory::create(task.second);
        std::string message = eff->apply(ctx);
        if (!message.empty()) messages.push_back(std::move(message));
    }
    return messages;
}

void EventScheduler::onWeekStart() {
    for (auto it = cooldown_.begin(); it != cooldown_.end();) {
        if (--it->second <= 0) it = cooldown_.erase(it);
        else ++it;
    }
}

Json EventScheduler::toJson() const {
    Json cd = Json::object();
    for (const auto& [id, w] : cooldown_) cd[id] = w;
    Json sched = Json::array();
    for (const auto& [week, eff] : scheduled_)
        sched.push_back(Json{{"week", week}, {"effect", eff}});
    return Json{{"cooldown", cd}, {"scheduled", sched}};
}

void EventScheduler::fromJson(const Json& j) {
    cooldown_.clear();
    if (j.contains("cooldown") && j["cooldown"].is_object())
        for (auto it = j["cooldown"].begin(); it != j["cooldown"].end(); ++it)
            cooldown_[it.key()] = it.value().get<int>();
    scheduled_.clear();
    if (j.contains("scheduled") && j["scheduled"].is_array())
        for (const auto& e : j["scheduled"])
            scheduled_.emplace_back(ju::getOr(e, "week", 1), e.value("effect", Json::object()));
}
