#pragma once
// ============================================================
// [story/StoryArc] NPC 剧情线（D 主责）
// 面向对象要点：
//   · 组合 —— 一条线"拥有"若干段剧情（Stage：事件指针 + 好感门槛）；
//   · 封装 —— 门槛排序在 addStage 里完成，调度器只问"有没有下一段"；
//   · optional —— 没有可触发段时返回 nullopt，不返回裸指针。
// ============================================================
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

class GameContext;
class NpcEvent;

class StoryArc {
public:
    struct Stage {
        const NpcEvent* event = nullptr;
        int gate = 0; // 好感门槛
    };

    StoryArc(std::string npcId, std::string title);

    void addStage(const NpcEvent& ev); // 按门槛升序插入（同门槛保持文件顺序）

    bool empty() const { return stages_.empty(); }
    std::size_t stageCount() const { return stages_.size(); }
    const std::string& npcId() const { return npcId_; }
    const std::string& title() const { return title_; }
    const std::vector<Stage>& stages() const { return stages_; }

    // 从事件和完成标记推导，不额外存一份章节号。
    std::string progress(const GameContext& ctx) const;

    // 当前可触发的下一段：门槛最低且 canTrigger 通过的那一段
    std::optional<Stage> next(const GameContext& ctx) const;

private:
    std::string npcId_;
    std::string title_;
    std::vector<Stage> stages_;
};
