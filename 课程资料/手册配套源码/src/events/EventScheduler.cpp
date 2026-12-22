// D05  昀  按事件类型组织候选项
// 加载时分别登记固定、随机和人物事件。人物邀请按好感门槛查看，随机抽取只给符合条件且不在冷却期的事件分票。
// 自测  两件事权重二和三，票号三属于第二件。再看人物邀请为何能跳过这次抽取。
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
    // 只遍历一次配置。固定和随机事件按原顺序排列，人物故事按编号归到各自的剧情线。
    for (const auto& ev : all_) {
        if (const auto* fixed = dynamic_cast<const FixedEvent*>(ev.get())) {
            fixed_.push_back(fixed);
        } else if (const auto* random = dynamic_cast<const RandomEvent*>(ev.get())) {
            random_.push_back(random);
        } else if (const auto* story = dynamic_cast<const NpcEvent*>(ev.get())) {
            const auto& id = story->npcId;
            if (!cfg_.npc(id)) continue;
            // 第一次见到陈默时创建他的剧情线。第二次找到同一条线，接着加入下一段。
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
    // 陈默收下咖啡券，好感从 32 到 40。先把他的邀请交回去，连随机数也不多抽一次。
    if (!npcId.empty()) {
        const auto* story = npcStory(ctx, npcId);
        if (story) return story;
    }
    if (!rng_.chance(cfg_.balance().eventChance)) return nullptr;
    return rollRandom(ctx);
}

const GameEvent* EventScheduler::rollRandom(const GameContext& ctx) {
    // 每件事和它的票号上限放在一起。权重为 2、3 时，分别拿到 1～2 和 3～5 号。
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
        // 假如这次没有人物邀请，轮到随机事件。第一件事有 2 张票，第二件有 3 张，一共有 5 张。
        total += std::max(1, event->weight(ctx));
        // 把事件和最后一张票的号码放在一起。第一件事记 2，第二件事记 5。
        candidates.push_back({event, total});
    }
    if (candidates.empty()) return nullptr;
    // 从 1 到 5 里只抽一次。假设抽到 3。
    const int ticket = rng_.range(1, total);
    for (const auto& candidate : candidates) {
        // 3 大于 2，跳过第一件事。3 小于或等于 5，选中第二件事。
        if (ticket <= candidate.lastTicket) return candidate.event;
    }
    return nullptr;
}

void EventScheduler::markTriggered(const GameEvent& ev) {
    auto* r = dynamic_cast<const RandomEvent*>(&ev);
    if (r && r->cooldownWeeks > 0) cooldown_[r->id] = r->cooldownWeeks + 1; // 本周结算时递减一次
}

void EventScheduler::scheduleEffect(int dueWeek, Json effectJson) {
    scheduled_.emplace_back(dueWeek, std::move(effectJson));
}

void EventScheduler::applyDueEffects(GameContext& ctx) {
    // 周结算发生在周翻转之后：正在结算的是 time->settledWeek()
    // 读取本次正在结算的周数。
    int now = ctx.time->settledWeek();
    for (auto it = scheduled_.begin(); it != scheduled_.end();) {
        // 如果约定周数小于或等于当前结算周，就到期了。
        if (it->first <= now) {
            auto eff = EffectFactory::create(it->second);
            // 执行到期的效果。
            eff->apply(ctx);
            // 执行后从等待列表移除，避免下次又做一次。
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
