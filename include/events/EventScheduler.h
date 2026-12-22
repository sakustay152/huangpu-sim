// 功能导读  把固定事件、人物故事、随机事件分开追踪。尤其注意随机冷却和延迟效果有不同的时间判断。
// 配套文件  src/events/EventScheduler.cpp
//
// D05  昀  按事件类型组织候选项
// 加载时分别登记固定、随机和人物事件。人物邀请按好感门槛查看，随机抽取只给符合条件且不在冷却期的事件分票。
// 自测  两件事权重二和三，票号三属于第二件。再看人物邀请为何能跳过这次抽取。
#pragma once
// ============================================================
// [events/EventScheduler] 事件调度（昀 · 事件与剧情）
// 分工 7.5：权重、冷却、条件（周数/地点/flag/好感/资产）、
// 每日触发（rollRandom）+ 每周固定节点（fixedForWeek）+ 延迟效果队列。
// ============================================================
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/ISaveable.h"
#include "util/Json.h"
#include "story/StoryArc.h"

class ConfigManager;
class GameContext;
class GameEvent;
class Random;
class NpcEvent;
class FixedEvent;
class RandomEvent;

class EventScheduler : public ISaveable {
public:
    EventScheduler(const ConfigManager& cfg, Random& rng);

    // 从 events.json 构建全部事件（启动时调用一次；解析失败抛异常）
    void buildFromConfig();

    // 第 week 周开局的固定节点（已过滤"已触发/条件不符"）
    std::vector<const GameEvent*> fixedForWeek(int week, const GameContext& ctx) const;

    const std::map<std::string, StoryArc>& arcs() const { return arcs_; }

    // 一次耗时行动至多触发一件事。先问刚互动的同学，再决定是否抽随机事件。
    const GameEvent* afterAction(const GameContext& ctx, const std::string& npcId);

    // 默认只返回符合条件的支线。社交页还可以查看尚未达到的好感门槛。
    const NpcEvent* npcStory(const GameContext& ctx, const std::string& npcId,
                             bool preview = false) const;

    // 行动后摇一个随机事件；没有合格候选返回 nullptr
    const GameEvent* rollRandom(const GameContext& ctx);

    // 事件被选择后登记冷却（随机事件）
    void markTriggered(const GameEvent& ev);

    // 延迟效果队列（ScheduledEffect 调用；due 与"正在结算的周"比较）
    // 这里约定记录到哪一周执行，以及要执行什么。
    void scheduleEffect(int dueWeek, Json effectJson);
    void applyDueEffects(GameContext& ctx);

    // 周开始：冷却递减
    void onWeekStart();

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const ConfigManager& cfg_;
    Random& rng_;
    std::vector<std::unique_ptr<GameEvent>> all_;
    // 下面两个列表借用 all_ 中的事件。重新加载前清空，避免保留上一局的地址。
    std::vector<const FixedEvent*> fixed_;
    std::vector<const RandomEvent*> random_;
    std::map<std::string, StoryArc> arcs_; // 事件由 all_ 持有，剧情线只记录引用。
    std::map<std::string, int> cooldown_;          // 事件 id → 剩余冷却周
    std::vector<std::pair<int, Json>> scheduled_;  // 到期周 → 效果 JSON
};
