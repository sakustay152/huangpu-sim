#pragma once
// ============================================================
// [events/EventScheduler] 事件调度（D 主责；A 集成最小版）
// 分工 7.5：权重、冷却、条件（周数/地点/flag/好感/资产）、
// 每日触发（rollRandom）+ 每周固定节点（fixedForWeek）+ 延迟效果队列。
// ============================================================
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/ISaveable.h"
#include "story/StoryArc.h"
#include "util/Json.h"

class ConfigManager;
class GameContext;
class GameEvent;
class Random;

class EventScheduler : public ISaveable {
public:
    EventScheduler(const ConfigManager& cfg, Random& rng);
    ~EventScheduler(); // out-of-line：unique_ptr<GameEvent> 需要完整类型

    // 从 events.json 构建全部事件（启动时调用一次；解析失败抛异常）
    void buildFromConfig();

    // 第 week 周开局的固定节点（已过滤"已触发/条件不符"）
    std::vector<const GameEvent*> fixedForWeek(int week, const GameContext& ctx) const;

    // 行动后摇一个随机事件；没有合格候选返回 nullptr
    const GameEvent* rollRandom(const GameContext& ctx);

    // NPC 剧情节点：好感门槛 + 事件条件满足即触发（优先于随机事件）；
    // 同一 NPC 多段剧情由 StoryArc 按门槛升序给出。
    const GameEvent* rollNpc(const GameContext& ctx);

    // 剧情线（供调试/测试：每位 NPC 有几段、门槛各是多少）
    const std::vector<StoryArc>& arcs() const { return arcs_; }

    std::string storyHint(const std::string& npcId, const GameContext& ctx) const;

    // 多人接力的实际参与进度（和对话完成度分开）
    std::string relayHint(const GameContext& ctx) const;

    // 事件被选择后登记冷却（随机事件）
    void markTriggered(const GameEvent& ev);

    // 延迟效果队列（ScheduledEffect 调用；due 与"正在结算的周"比较）
    void scheduleEffect(int dueWeek, Json effectJson);
    std::vector<std::string> applyDueEffects(GameContext& ctx);

    // 周开始：冷却递减
    void onWeekStart();

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const ConfigManager& cfg_;
    Random& rng_;
    std::vector<std::unique_ptr<GameEvent>> all_; // 全部事件（多态持有）
    std::vector<StoryArc> arcs_;                  // 每位 NPC 一条剧情线
    std::map<std::string, int> cooldown_;          // 事件 id → 剩余冷却周
    std::vector<std::pair<int, Json>> scheduled_;  // 到期周 → 效果 JSON
};
