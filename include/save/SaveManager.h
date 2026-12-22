// 功能导读  从存档槽追至文件路径，再区分读取 JSON、验证数据和替换游戏三个动作。替换发生在窗口一侧。
// 配套文件  src/save/SaveManager.cpp
//
// A12  林  读档失败后保留当前进度
// 先构造候选对局，恢复各对象和随机状态。所有检查通过后才接管候选局，异常时恢复原先的随机状态。
// 自测  用测试中的损坏数据回退，再比较原局余额和下一次随机结果。
#pragma once
// ============================================================
// [save/SaveManager] 存档管理（组长 A 维护）
// 分工 7.2：5 个手动槽位 + 自动存档（每周日）；JSON；版本号；
// 原子写入（先写 .tmp 再替换）；坏档返回错误信息不崩溃。
// ============================================================
#include <memory>
#include <string>
#include <vector>

#include "util/Json.h"

class GameContext;
class ConfigManager;
class EventBus;
class Random;

class SaveManager {
public:
    static constexpr int kAutoSlot = 0;
    // 这里规定有 5 个手动存档位置。
    static constexpr int kManualSlots = 5; // 1..5

    explicit SaveManager(std::string dir) : dir_(std::move(dir)) {}

    struct SlotInfo {
        int slot = 0;
        bool exists = false;
        int version = 0;
        std::string summary; // 给玩家看的一行摘要
    };

    // 窗口与测试共用。读档只返回完整的新对局，失败时保留原对局与随机序列。
    bool saveGame(int slot, const GameContext& ctx, std::string& err);
    std::unique_ptr<GameContext> loadGame(int slot, const ConfigManager& config,
                                          Random& rng, EventBus& bus, std::string& err);
    bool save(int slot, const Json& data, std::string* err = nullptr);
    Json load(int slot, std::string* err = nullptr); // 失败返回 null 且带 err
    bool remove(int slot, std::string* err = nullptr); // R7：删除槽位存档（不存在也返回 true）
    std::vector<SlotInfo> listSlots(const ConfigManager* config = nullptr) const;

private:
    std::string pathFor(int slot) const;
    void ensureDir() const;

    std::string dir_;
};
