#pragma once
#include "core/ISaveable.h"

class Wallet : public ISaveable {
public:
    Wallet() = default;
    explicit Wallet(int money) : money_(money) {}

    int get() const { return money_; }
    bool canAfford(int amount) const { return money_ >= amount; }

    void add(int amount) { if (amount > 0) money_ += amount; }

    bool spend(int amount) {
        if (amount < 0 || money_ < amount) return false;
        money_ -= amount;
        return true;
    }

    void charge(int amount) { if (amount > 0) money_ -= amount; }

    Json toJson() const override { return Json{{"money", money_}}; }
    void fromJson(const Json& j) override;

private:
    int money_ = 0;
};
