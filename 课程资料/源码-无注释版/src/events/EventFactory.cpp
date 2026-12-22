#include "events/EventFactory.h"

#include <set>
#include <stdexcept>

#include "core/ConfigManager.h"
#include "events/Condition.h"
#include "events/Effect.h"
#include "events/GameEvent.h"
#include "util/JsonUtil.h"

std::unique_ptr<GameEvent> EventFactory::create(const Json& e, const ConfigManager& cfg) {
    std::string type = ju::getOr<std::string>(e, "type", "random");
    std::string id = ju::getOr<std::string>(e, "id", "");
    if (id.empty()) throw std::runtime_error("events.json 存在缺少 id 的事件");

    std::unique_ptr<GameEvent> ev;
    if (type == "random") {
        auto r = std::make_unique<RandomEvent>();
        r->weightValue = ju::getOr(e, "weight", 10);
        r->cooldownWeeks = ju::getOr(e, "cooldown", 2);
        ev = std::move(r);
    } else if (type == "fixed") {
        auto f = std::make_unique<FixedEvent>();
        f->week = ju::getOr(e, "week", 1);
        ev = std::move(f);
    } else if (type == "npc") {
        auto n = std::make_unique<NpcEvent>();
        n->npcId = ju::getOr<std::string>(e, "npc", "");
        if (e.contains("conditions")) {
            for (const auto& c : e["conditions"]) {
                if (ju::getOr<std::string>(c, "type", "") != "weekBetween") continue;
                n->firstWeek = ju::getOr(c, "min", 1);
                n->lastWeek = ju::getOr(c, "max", 12);
            }
        }
        n->minAffinity = ju::getOr(e, "minAffinity", 0);
        if (!e.contains("minAffinity") || n->minAffinity < 0 || n->minAffinity > 100)
            throw std::runtime_error("事件 " + id + " 的好感门槛应在 0 到 100 之间");
        if (!cfg.npc(n->npcId)) throw std::runtime_error("事件 " + id + " 引用了不存在的 NPC: " + n->npcId);
        ev = std::move(n);
    } else {
        throw std::runtime_error("事件 " + id + " 的类型未知: " + type);
    }

    ev->id = id;
    ev->name = ju::getOr<std::string>(e, "name", id);
    ev->text = ju::getOr<std::string>(e, "text", "");
    ev->once = ju::getOr(e, "once", false);

    if (ev->name.empty() || ev->text.empty()) throw std::runtime_error("事件 " + id + " 缺少标题或剧情");
    if (e.contains("conditions") && !e["conditions"].is_array())
        throw std::runtime_error("事件 " + id + " 的条件必须是数组");
    if (e.contains("conditions"))
        for (const auto& c : e["conditions"])
            ev->conditions.push_back(ConditionFactory::create(c));

    if (e.contains("choices") && e["choices"].is_array()) {
        for (const auto& c : e["choices"]) {
            GameEvent::Choice choice;
            choice.text = ju::getOr<std::string>(c, "text", "");
            choice.reply = ju::getOr<std::string>(c, "reply", "");
            if (choice.text.empty() || !c.contains("effects") || !c["effects"].is_array())
                throw std::runtime_error("事件 " + id + " 需要选项文字和效果数组，无效果请写 []");
            if (!c["effects"].empty())
                for (const auto& eff : c["effects"])
                    choice.effects.push_back(EffectFactory::create(eff));
            ev->choices.push_back(std::move(choice));
        }
    }
    if (ev->choices.empty()) throw std::runtime_error("事件 " + id + " 没有任何选项");
    return ev;
}

std::vector<std::unique_ptr<GameEvent>> EventFactory::buildAll(const ConfigManager& cfg) {
    std::vector<std::unique_ptr<GameEvent>> out;
    std::set<std::string> ids;
    const Json& raw = cfg.rawEvents();
    for (const auto& e : raw) {
        auto ev = create(e, cfg);
        if (!ids.insert(ev->id).second)
            throw std::runtime_error("events.json 事件 id 重复: " + ev->id);
        out.push_back(std::move(ev));
    }
    return out;
}
