#pragma once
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

    void buildFromConfig();

    std::vector<const GameEvent*> fixedForWeek(int week, const GameContext& ctx) const;

    const std::map<std::string, StoryArc>& arcs() const { return arcs_; }

    const GameEvent* afterAction(const GameContext& ctx, const std::string& npcId);

    const NpcEvent* npcStory(const GameContext& ctx, const std::string& npcId,
                             bool preview = false) const;

    const GameEvent* rollRandom(const GameContext& ctx);

    void markTriggered(const GameEvent& ev);

    void scheduleEffect(int dueWeek, Json effectJson);
    void applyDueEffects(GameContext& ctx);

    void onWeekStart();

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const ConfigManager& cfg_;
    Random& rng_;
    std::vector<std::unique_ptr<GameEvent>> all_;
    std::vector<const FixedEvent*> fixed_;
    std::vector<const RandomEvent*> random_;
    std::map<std::string, StoryArc> arcs_;
    std::map<std::string, int> cooldown_;
    std::vector<std::pair<int, Json>> scheduled_;
};
