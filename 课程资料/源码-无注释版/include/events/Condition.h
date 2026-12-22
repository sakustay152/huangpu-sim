#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/ICondition.h"
#include "util/Json.h"

class GameContext;

class WeekBetween : public ICondition {
public:
    WeekBetween(int min, int max) : min_(min), max_(max) {}
    bool test(const GameContext& ctx) const override;
private:
    int min_, max_;
};

class LocationIs : public ICondition {
public:
    explicit LocationIs(std::string locId) : locId_(std::move(locId)) {}
    bool test(const GameContext& ctx) const override;
private:
    std::string locId_;
};

class MinMoney : public ICondition {
public:
    explicit MinMoney(int v) : v_(v) {}
    bool test(const GameContext& ctx) const override;
private:
    int v_;
};

class TotalAssetsMin : public ICondition {
public:
    explicit TotalAssetsMin(int v) : v_(v) {}
    bool test(const GameContext& ctx) const override;
private:
    int v_;
};

class StockSkillAtLeast : public ICondition {
public:
    explicit StockSkillAtLeast(int v) : v_(v) {}
    bool test(const GameContext& ctx) const override;
private:
    int v_;
};

class StudyAtLeast : public ICondition {
public:
    explicit StudyAtLeast(int v) : v_(v) {}
    bool test(const GameContext& ctx) const override;
private:
    int v_;
};

class HasFlag : public ICondition {
public:
    explicit HasFlag(std::string flag) : flag_(std::move(flag)) {}
    bool test(const GameContext& ctx) const override;
private:
    std::string flag_;
};

class AffinityMin : public ICondition {
public:
    AffinityMin(std::string npcId, int v) : npcId_(std::move(npcId)), v_(v) {}
    bool test(const GameContext& ctx) const override;
private:
    std::string npcId_;
    int v_;
};

class AffinityAnyMin : public ICondition {
public:
    explicit AffinityAnyMin(int v) : v_(v) {}
    bool test(const GameContext& ctx) const override;
private:
    int v_;
};

class InventoryNotEmpty : public ICondition {
public:
    bool test(const GameContext& ctx) const override;
};

class AlwaysTrue : public ICondition {
public:
    bool test(const GameContext&) const override { return true; }
};

class ConditionFactory {
public:
    static std::unique_ptr<ICondition> create(const Json& j);
};
