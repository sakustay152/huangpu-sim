#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/IEffect.h"
#include "util/Json.h"

class ICondition;

class MoneyEffect : public IEffect {
public:
    explicit MoneyEffect(int amount) : amount_(amount) {}
    std::string apply(GameContext& ctx) const override;
    int estimateMoneyDelta() const override { return amount_; }
private:
    int amount_;
};

class RandomMoneyEffect : public IEffect {
public:
    RandomMoneyEffect(int min, int max) : min_(min), max_(max) {}
    std::string apply(GameContext& ctx) const override;
    int estimateMoneyDelta() const override { return (min_ + max_) / 2; }
private:
    int min_, max_;
};

class AffinityEffect : public IEffect {
public:
    AffinityEffect(std::string npcId, int delta) : npcId_(std::move(npcId)), delta_(delta) {}
    std::string apply(GameContext& ctx) const override;
private:
    std::string npcId_;
    int delta_;
};

class FlagEffect : public IEffect {
public:
    explicit FlagEffect(std::string flag) : flag_(std::move(flag)) {}
    std::string apply(GameContext& ctx) const override;
private:
    std::string flag_;
};

class PriceShockEffect : public IEffect {
public:
    PriceShockEffect(std::string goodsId, double mult, int days)
        : goodsId_(std::move(goodsId)), mult_(mult), days_(days) {}
    std::string apply(GameContext& ctx) const override;
private:
    std::string goodsId_;
    double mult_;
    int days_;
};

class ItemEffect : public IEffect {
public:
    ItemEffect(std::string goodsId, int qty) : goodsId_(std::move(goodsId)), qty_(qty) {}
    std::string apply(GameContext& ctx) const override;
    int estimateMoneyDelta() const override;
private:
    std::string goodsId_;
    int qty_;
};

class StudyEffect : public IEffect {
public:
    explicit StudyEffect(int delta) : delta_(delta) {}
    std::string apply(GameContext& ctx) const override;
private:
    int delta_;
};

class StaminaEffect : public IEffect {
public:
    explicit StaminaEffect(int delta) : delta_(delta) {}
    std::string apply(GameContext& ctx) const override;
private:
    int delta_;
};

class ScheduledEffect : public IEffect {
public:
    ScheduledEffect(int weeks, Json effectJson)
        : weeks_(weeks), effectJson_(std::move(effectJson)) {}
    std::string apply(GameContext& ctx) const override;
private:
    int weeks_;
    Json effectJson_;
};

class IfEffect : public IEffect {
public:
    IfEffect(std::unique_ptr<ICondition> cond, std::vector<std::unique_ptr<IEffect>> effects);
    ~IfEffect() override;
    std::string apply(GameContext& ctx) const override;
    int estimateMoneyDelta() const override;
private:
    std::unique_ptr<ICondition> cond_;
    std::vector<std::unique_ptr<IEffect>> effects_;
};

class EffectFactory {
public:
    static std::unique_ptr<IEffect> create(const Json& j);
};
