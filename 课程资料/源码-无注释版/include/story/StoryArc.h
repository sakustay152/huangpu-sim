#pragma once
#include <vector>

class GameContext;
class NpcEvent;

class StoryArc {
public:
    void addStage(const NpcEvent& event);
    const NpcEvent* next(const GameContext& ctx, bool preview) const;

private:
    std::vector<const NpcEvent*> stages_;
};
