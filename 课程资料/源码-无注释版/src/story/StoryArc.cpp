#include "story/StoryArc.h"
#include "core/GameContext.h"
#include "events/GameEvent.h"
#include "story/StoryFlags.h"

void StoryArc::addStage(const NpcEvent& event) {
    auto pos = stages_.begin();
    while (pos != stages_.end() && (*pos)->minAffinity <= event.minAffinity) ++pos;
    stages_.insert(pos, &event);
}

const NpcEvent* StoryArc::next(const GameContext& ctx, bool preview) const {
    const NpcEvent* upcoming = nullptr;
    for (const auto* story : stages_) {
        if (story->canTrigger(ctx)) return story;
        if (preview && !upcoming && !ctx.flags->hasAnswered(story->id))
            upcoming = story;
    }
    return upcoming;
}
