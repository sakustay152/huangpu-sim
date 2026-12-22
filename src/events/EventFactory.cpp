// 功能导读  从 events.json 选一个事件编号，按类型创建具体事件，再把条件和选项里的效果依次装入。
// 跨文件追踪  F14。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/events/EventFactory.h
//
// D02  昀  把故事配置变成对象
// 工厂按类型建立具体事件，把条件和选项效果组装进去。事件拥有这些对象，界面只读取问题和答案。
// 自测  找一条人物邀请，指出哪个字段管地点、哪个字段管奖励。
#include "events/EventFactory.h"

#include <set>
#include <stdexcept>

#include "core/ConfigManager.h"
#include "events/Condition.h"
#include "events/Effect.h"
#include "events/GameEvent.h"
#include "util/JsonUtil.h"

std::unique_ptr<GameEvent> EventFactory::create(const Json& e, const ConfigManager& cfg) {
    // 从资料中找 type，也就是类型。
    std::string type = ju::getOr<std::string>(e, "type", "random");
    std::string id = ju::getOr<std::string>(e, "id", "");
    if (id.empty()) throw std::runtime_error("events.json 存在缺少 id 的事件");

    std::unique_ptr<GameEvent> ev;
    // F14.01  读取配置的 type，分支创建具体的随机、固定或人物事件。创建结束后统一按 GameEvent 管理。
    if (type == "random") {
        auto r = std::make_unique<RandomEvent>();
        r->weightValue = ju::getOr(e, "weight", 10);
        r->cooldownWeeks = ju::getOr(e, "cooldown", 2);
        ev = std::move(r);
    // 如果读到的是 fixed，就走固定事件这条路。
    } else if (type == "fixed") {
        // 创建一个固定事件。
        auto f = std::make_unique<FixedEvent>();
        // 从 week 读周数。若这项缺失，默认用 1。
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
        // 从数据里读出最低好感。这里取出的是一个数。
        n->minAffinity = ju::getOr(e, "minAffinity", 0);
        // 好感最多 100。要是误写成 101，启动时会告诉我们哪条事件需要修改。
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
            // F14.02  每个条件交给条件工厂，返回的对象由事件持有。运行时只需通过统一的 test 接口询问。
            ev->conditions.push_back(ConditionFactory::create(c));

    if (e.contains("choices") && e["choices"].is_array()) {
        for (const auto& c : e["choices"]) {
            GameEvent::Choice choice;
            choice.text = ju::getOr<std::string>(c, "text", "");
            // 选项还可以有一句回应。选择不帮忙时，陈默会说“去吧，别迟到。”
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
