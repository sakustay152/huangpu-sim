#pragma once

#include <optional>
#include <string>
#include <vector>
#include "economy/Rumor.h"
#include "util/Json.h"

class ConfigManager;
class Random;

// 情报是对下一周行情的概率性提示，不直接修改商品价格或玩家资金。
class NewsSystem {
public:
    NewsSystem(const ConfigManager& config, Random& random);

    Rumor rollRumor(int currentWeek, const std::string& source = "室友");
    double influenceTrend(const std::string& goodsId, double currentTrend, double amplitude, int targetWeek);
    void appendFriendTip();
    void consumePending();

    bool hasPending() const noexcept { return pending_.has_value(); }
    const std::optional<Rumor>& pending() const noexcept { return pending_; }
    const std::vector<std::string>& texts() const noexcept { return texts_; }

    Json toJson() const;
    void fromJson(const Json& value);
    void restoreLegacy(const Json& pendingRumor, const Json& rumorTexts, int currentWeek = 1);

private:
    const ConfigManager& config_;
    Random& random_;
    std::optional<Rumor> pending_;
    std::vector<std::string> texts_;
};
