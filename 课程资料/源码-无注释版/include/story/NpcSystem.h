#pragma once
#include <map>
#include <string>

#include "core/ISaveable.h"

class ConfigManager;
class Random;
struct SocialTopic;

class NpcSystem : public ISaveable {
public:
    explicit NpcSystem(const ConfigManager& cfg);

    SocialTopic drawTopic(const std::string& npcId, Random& rng);
    std::string affinityReport(const std::string& npcId, int before) const;
    int affinity(const std::string& npcId) const;
    void addAffinity(const std::string& npcId, int delta);
    bool atLeast(const std::string& npcId, int v) const { return affinity(npcId) >= v; }

    void markSocial(const std::string& npcId, int week, int day = -1);
    bool socializedToday(const std::string& npcId, int week, int day) const;

    static int birthWeek(const std::string& npcId);

    void applyWeeklyDecay(int decay, int settledWeek);

    int maxAffinity() const;

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const ConfigManager& cfg_;
    std::map<std::string, int> affinity_;
    std::map<std::string, size_t> lastTopic_;
    std::map<std::string, int> lastSocialWeek_;
    std::map<std::string, int> lastSocialDay_;
};
