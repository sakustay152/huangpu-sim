#pragma once
#include <memory>
#include <optional>
#include <string>

#include "core/ICommand.h"
#include "player/StudySystem.h"

class MoveCommand : public ICommand {
public:
    explicit MoveCommand(std::string to) : to_(std::move(to)) {}
    std::string name() const override { return "移动"; }
    ActionResult execute(GameContext& ctx) const override;
private:
    std::string to_;
};

class WorkCommand : public ICommand {
public:
    std::string name() const override { return "打工"; }
    ActionResult execute(GameContext& ctx) const override;
};

enum class MarketSide { Buy, Sell };

class MarketTradeCommand : public ICommand {
public:
    static std::unique_ptr<MarketTradeCommand> fromInput(
        const GameContext& ctx, const std::string& input, std::string& error);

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

class SleepCommand : public ICommand {
public:
    std::string name() const override { return "睡觉"; }
    ActionResult execute(GameContext& ctx) const override;
};

class LearnStockCommand : public ICommand {
public:
    std::string name() const override { return "学股市知识"; }
    ActionResult execute(GameContext& ctx) const override;
};

class CaffeineCommand : public ICommand {
public:
    std::string name() const override { return "咖啡提神"; }
    ActionResult execute(GameContext& ctx) const override;
};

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

class GiftCommand : public ICommand {
public:
    GiftCommand(std::string npcId) : npcId_(std::move(npcId)) {}
    std::string name() const override { return "送礼"; }
    ActionResult execute(GameContext& ctx) const override;
private:
    std::string npcId_;
};
