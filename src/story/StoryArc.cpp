#include "story/StoryArc.h"

#include <algorithm>
#include <utility>

#include "core/GameContext.h"
#include "events/GameEvent.h"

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
