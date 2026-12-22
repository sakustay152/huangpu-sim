// 功能导读  读配置时先建立定义，再核对互相引用的编号。例如 social.json 里的礼物要能关联到 goods.json 的商品。
// 配套文件  src/core/ConfigManager.cpp
//
// A02  林  把数据的类型先定下来
// 同一种商品在不同地点会有不同的价格系数。商品定义保存编号、占格和限购等字段，配置管理器用编号提供查询。
// 自测  找二手教材的编号，区分显示名称与程序用的标识。
#pragma once
// ============================================================
// [core/ConfigManager] 配置管理器（组长 A 维护）
// 一次性加载 data/*.json 并做交叉校验（分工 7.2）：
//   - 商品的有售地点/价格系数引用的地点必须存在
//   - NPC 的驻地必须存在
//   - 数值必须合法（价格为正、区间有序）
// 配置错误在启动时暴露（fail fast），运行期不再怀疑数据。
// ============================================================
#include <string>
#include <vector>

#include "core/ConfigDefs.h"

class ConfigManager {
public:
    explicit ConfigManager(const std::string& dataDir); // 解析失败抛 std::runtime_error

    // balance() 让别处查看当前配置。实际开局还要看读进来的配置文件。
    const BalanceDef& balance() const { return balance_; }

    const std::vector<GoodsDef>& goods() const { return goods_; }
    const GoodsDef* goods(const std::string& id) const;

    const std::vector<LocationDef>& locations() const { return locations_; }
    const LocationDef* location(const std::string& id) const;

    const std::vector<NpcDef>& npcs() const { return npcs_; }
    const NpcDef* npc(const std::string& id) const;

    const std::vector<EndingDef>& endings() const { return endings_; }

    // events.json 原文（EventScheduler 启动时用 EventFactory 解析）
    const Json& rawEvents() const { return rawEvents_; }

    // social.json：NPC 社交选项池（v2 社交三选一）
    const SocialPoolDef* socialPool(const std::string& npcId) const;

    // achievements.json：成就定义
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
    std::map<std::string, SocialPoolDef> socialPools_; // npcId → 选项池
    std::vector<AchievementDef> achievements_;          // 成就定义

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
