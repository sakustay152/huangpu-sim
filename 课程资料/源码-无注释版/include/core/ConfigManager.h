#pragma once
#include <string>
#include <vector>

#include "core/ConfigDefs.h"

class ConfigManager {
public:
    explicit ConfigManager(const std::string& dataDir);

    const BalanceDef& balance() const { return balance_; }

    const std::vector<GoodsDef>& goods() const { return goods_; }
    const GoodsDef* goods(const std::string& id) const;

    const std::vector<LocationDef>& locations() const { return locations_; }
    const LocationDef* location(const std::string& id) const;

    const std::vector<NpcDef>& npcs() const { return npcs_; }
    const NpcDef* npc(const std::string& id) const;

    const std::vector<EndingDef>& endings() const { return endings_; }

    const Json& rawEvents() const { return rawEvents_; }

    const SocialPoolDef* socialPool(const std::string& npcId) const;

    const std::vector<AchievementDef>& achievements() const { return achievements_; }

    const std::string& dataDir() const { return dataDir_; }

private:
    std::string dataDir_;
    std::string pathOf(const char* name) const;

    BalanceDef balance_;
    std::vector<GoodsDef> goods_;
    std::vector<LocationDef> locations_;
    std::vector<NpcDef> npcs_;
    std::vector<EndingDef> endings_;
    Json rawEvents_;
    std::map<std::string, SocialPoolDef> socialPools_;
    std::vector<AchievementDef> achievements_;

    void loadBalance();
    void loadGoods();
    void loadLocations();
    void loadNpcs();
    void loadEndings();
    void loadEvents();
    void loadSocialPools();
    void loadAchievements();

    [[noreturn]] void fail(const std::string& what) const;
};
