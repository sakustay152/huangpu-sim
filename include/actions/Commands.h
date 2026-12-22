// 功能导读  先区分构造命令和调用 execute 两个时刻。前者记住选择，后者接触本局状态。调用者在 Session.cpp。
// 配套文件  src/actions/Commands.cpp
//
// C04  玺  让多种输入调用相同行动
// 解析时识别商品、方向和数量，执行时读取最新状态。时间对象负责记录消耗和日期变化，界面负责收集请求。
// 自测  比较指定数量、买满和数量为零的订单，找到各自停止的位置。
#pragma once
// ============================================================
// [actions/Commands] 玩家行动命令（Command 模式，分工 9）
// v2 时间系统：每个命令自己校验并扣除"体力 + 小时数"，
// 失败不消耗任何资源。睡觉推进到次日 8:00（周日凌晨触发周结算）。
// ============================================================
#include <memory>
#include <optional>
#include <string>

#include "core/ICommand.h"
#include "player/StudySystem.h" // 需要 StudyMode

// 移动到某地点（耗体力 + 1 小时，不再收路费）
class MoveCommand : public ICommand {
public:
    explicit MoveCommand(std::string to) : to_(std::move(to)) {}
    std::string name() const override { return "移动"; }
    ActionResult execute(GameContext& ctx) const override;
private:
    std::string to_;
};

// 在当前地点打工（食堂/超市/西门有正式岗位，其余为打零工；一次 8 小时班）
class WorkCommand : public ICommand {
public:
    std::string name() const override { return "打工"; }
    ActionResult execute(GameContext& ctx) const override;
};

// Buy 表示买，Sell 表示卖。
enum class MarketSide { Buy, Sell };

class MarketTradeCommand : public ICommand {
public:
    // 文字订单的解析入口供自动测试使用。成功交回命令，失败交回错误提示。
    static std::unique_ptr<MarketTradeCommand> fromInput(
        const GameContext& ctx, const std::string& input, std::string& error);

    // 空数量表示买入上限或卖出全部，按执行时的状态计算。
    MarketTradeCommand(MarketSide side, std::string goodsId, std::optional<int> quantity)
        : side_(side), goodsId_(std::move(goodsId)), quantity_(quantity) {}
    std::string name() const override { return side_ == MarketSide::Buy ? "市场买入" : "市场卖出"; }
    ActionResult execute(GameContext& ctx) const override;
private:
    int requestedQuantity(const GameContext& ctx) const;
    MarketSide side_;
    std::string goodsId_;
    std::optional<int> quantity_;
};

// 图书馆学习（+3 平时分；熬夜模式多加分但耗体力，体力不足自动退化）
class StudyCommand : public ICommand {
public:
    explicit StudyCommand(StudyMode mode = StudyMode::Normal) : mode_(mode) {}
    std::string name() const override {
        return mode_ == StudyMode::AllNighter ? "熬夜学习" : "学习";
    }
    ActionResult execute(GameContext& ctx) const override;
private:
    StudyMode mode_;
};

// 宿舍睡觉（推进到次日 8:00；睡得越久体力回得越多，睡满 8 小时回满；
// 10% 概率失眠；熬过凌晨 2 点不睡会昏迷——由 Session 统一处理）
class SleepCommand : public ICommand {
public:
    std::string name() const override { return "睡觉"; }
    ActionResult execute(GameContext& ctx) const override;
};

// 学股市知识（耗大量体力 + 2 小时，提升股力）
class LearnStockCommand : public ICommand {
public:
    std::string name() const override { return "学股市知识"; }
    ActionResult execute(GameContext& ctx) const override;
};

// 咖啡提神（炒股屏快捷动作）：消耗 1 张咖啡券恢复体力，不耗时间
class CaffeineCommand : public ICommand {
public:
    std::string name() const override { return "咖啡提神"; }
    ActionResult execute(GameContext& ctx) const override;
};

// 社交：玩家在 SocialScreen 三选一后执行（好感 +5/0/-5 由选项池决定）
class SocialPickCommand : public ICommand {
public:
    SocialPickCommand(std::string npcId, std::string text, int delta, std::string reply = {})
        : npcId_(std::move(npcId)), text_(std::move(text)), delta_(delta), reply_(std::move(reply)) {}
    std::string name() const override { return "社交"; }
    ActionResult execute(GameContext& ctx) const override;
private:
    std::string npcId_;
    std::string text_;
    int delta_;
    std::string reply_;
};

// 送礼：消耗 NPC 的专属赠礼商品 1 件（1 小时 + 3 体力，好感 +giftAffinity）
class GiftCommand : public ICommand {
public:
    GiftCommand(std::string npcId) : npcId_(std::move(npcId)) {}
    std::string name() const override { return "送礼"; }
    ActionResult execute(GameContext& ctx) const override;
private:
    std::string npcId_;
};
