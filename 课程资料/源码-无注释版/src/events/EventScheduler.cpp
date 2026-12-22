#include "events/EventScheduler.h"

#include <algorithm>

#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "events/Effect.h"
#include "events/EventFactory.h"
#include "events/GameEvent.h"
#include "time/TimeSystem.h"
#include "util/JsonUtil.h"

EventScheduler::EventScheduler(const ConfigManager& cfg, Random& rng) : cfg_(cfg), rng_(rng) {}

void EventScheduler::buildFromConfig() {
    fixed_.clear();
    random_.clear();
    arcs_.clear();
    all_ = EventFactory::buildAll(cfg_);
    for (const auto& ev : all_) {
        if (const auto* fixed = dynamic_cast<const FixedEvent*>(ev.get())) {
            fixed_.push_back(fixed);
        } else if (const auto* random = dynamic_cast<const RandomEvent*>(ev.get())) {
            random_.push_back(random);
        } else if (const auto* story = dynamic_cast<const NpcEvent*>(ev.get())) {
            const auto& id = story->npcId;
            if (!cfg_.npc(id)) continue;
            arcs_[id].addStage(*story);
        }
    }
    cooldown_.clear();
    scheduled_.clear();
}

std::vector<const GameEvent*> EventScheduler::fixedForWeek(int week, const GameContext& ctx) const {
    std::vector<const GameEvent*> out;
    for (const auto* event : fixed_) {
        if (event->week == week && event->canTrigger(ctx)) out.push_back(event);
    }
    return out;
}

const NpcEvent* EventScheduler::npcStory(const GameContext& ctx, const std::string& npcId,
                                           bool preview) const {
    const auto found = arcs_.find(npcId);
    if (found == arcs_.end()) return nullptr;
    return found->second.next(ctx, preview);
}

const GameEvent* EventScheduler::afterAction(const GameContext& ctx, const std::string& npcId) {
    if (!npcId.empty()) {
        const auto* story = npcStory(ctx, npcId);
        if (story) return story;
    }
    if (!rng_.chance(cfg_.balance().eventChance)) return nullptr;
    return rollRandom(ctx);
}

const GameEvent* EventScheduler::rollRandom(const GameContext& ctx) {
    struct Candidate {
        const RandomEvent* event;
        int lastTicket;
    };
    std::vector<Candidate> candidates;
    int total = 0;
    for (const auto* event : random_) {
        const auto wait = cooldown_.find(event->id);
        if (wait != cooldown_.end() && wait->second > 0) continue;
        if (!event->canTrigger(ctx)) continue;
        total += std::max(1, event->weight(ctx));
        candidates.push_back({event, total});
    }
    if (candidates.empty()) return nullptr;
    const int ticket = rng_.range(1, total);
    for (const auto& candidate : candidates) {
        if (ticket <= candidate.lastTicket) return candidate.event;
    }
    return nullptr;
}

void EventScheduler::markTriggered(const GameEvent& ev) {
    auto* r = dynamic_cast<const RandomEvent*>(&ev);
    if (r && r->cooldownWeeks > 0) cooldown_[r->id] = r->cooldownWeeks + 1;
}

void EventScheduler::scheduleEffect(int dueWeek, Json effectJson) {
    scheduled_.emplace_back(dueWeek, std::move(effectJson));
}

void EventScheduler::applyDueEffects(GameContext& ctx) {
    int now = ctx.time->settledWeek();
    for (auto it = scheduled_.begin(); it != scheduled_.end();) {
        if (it->first <= now) {
            auto eff = EffectFactory::create(it->second);
            eff->apply(ctx);
            it = scheduled_.erase(it);
        } else {
            ++it;
        }
    }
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
