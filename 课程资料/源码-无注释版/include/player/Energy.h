#pragma once
#include "core/ISaveable.h"
#include "util/Json.h"

class ConfigManager;

class EnergySystem : public ISaveable {
public:
    explicit EnergySystem(const ConfigManager& cfg);

    int get() const { return stamina_; }
    int max() const { return max_; }
    bool isLow() const;

    bool spend(int cost);
    void add(int amount);
    void restoreFull() { stamina_ = max_; }

    void reduceMax(int amount) {
        max_ -= amount;
        if (max_ < 0) max_ = 0;
        if (stamina_ > max_) stamina_ = max_;
    }

    void restoreMax(int baseMax) {
        max_ = baseMax;
        if (stamina_ > max_) stamina_ = max_;
    }

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const int baseMax_;
    int max_;
    int lowThreshold_;
    int stamina_;
};
