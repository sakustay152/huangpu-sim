#include "story/StoryArc.h"

#include <algorithm>
#include <utility>

#include "core/GameContext.h"
#include "events/GameEvent.h"
#include "events/Condition.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"

StoryArc::StoryArc(std::string npcId, std::string title)
    : npcId_(std::move(npcId)), title_(std::move(title)) {}

void StoryArc::addStage(const NpcEvent& ev) {
    Stage stage{&ev, ev.minAffinity};
    // 稳定插入：只在"门槛严格更小"的位置插队，同门槛的段保持内容文件顺序
    auto pos = std::find_if(stages_.begin(), stages_.end(),
                            [&stage](const Stage& s) { return stage.gate < s.gate; });
    stages_.insert(pos, stage);
}

std::optional<StoryArc::Stage> StoryArc::next(const GameContext& ctx) const {
    for (const auto& stage : stages_) {
        if (!stage.event) continue;
        if (stage.event->canTrigger(ctx)) return stage;
    }
    return std::nullopt;
}

std::string StoryArc::progress(const GameContext& ctx) const {
    std::size_t done = 0;
    const Stage* pending = nullptr;
    for (const auto& s : stages_) {
        if (ctx.flags->has("evt_done_" + s.event->id)) ++done;
        else if (!pending) pending = &s;
    }
    const std::string prefix = "故事 " + std::to_string(done) + "/" +
                               std::to_string(stages_.size()) + " · ";
    if (!pending) return prefix + "本学期的故事已完结";
    const NpcEvent& nextEvent = *pending->event;
    std::string window;
    for (const auto& cond : nextEvent.conditions) {
        // 本项目 NPC 的 hasFlag 是前一段的选择。拒绝后保留社交，不再误导玩家刷好感。
        if (dynamic_cast<const HasFlag*>(cond.get()) && !cond->test(ctx))
            return prefix + "上次没有接下邀约，这条线已收尾";
        if (auto* w = dynamic_cast<const WeekBetween*>(cond.get())) {
            if (ctx.time->week() > w->lastWeek()) return prefix + "错过了本学期的邀约";
            window = " · 第" + std::to_string(w->firstWeek()) + "–" +
                     std::to_string(w->lastWeek()) + "周";
        }
    }
    const std::string goal = " · 好感 " + std::to_string(ctx.npcs->affinity(npcId_)) +
                             "/" + std::to_string(pending->gate);
    return prefix + nextEvent.name + goal + window +
           (nextEvent.canTrigger(ctx) ? " · 行动后见" : "");
}
