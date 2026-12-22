#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "core/ConfigDefs.h"
#include "core/ISaveable.h"
#include "core/ITimeListener.h"
#include "economy/NewsSystem.h"

class Random;
class IPriceModel;
class ConfigManager;

struct MarketSettings {
    double minPrice = 1.0;
    double maxPrice = 999999.0;
    double maxDailyChange = 0.15;
    double maxWeeklyChange = 0.30;
    double maxShockMultiplier = 3.0;
    double dailySpecialDiscount = 0.75;
    int maxShockDays = 30;
    int rumorCost = 30;
    double dailyStockReplenishRatio = 0.20;
    double stockCapacityMultiplier = 3.0;
};

class Market : public ISaveable, public ITimeListener {
public:
    Market(const ConfigManager& config, Random& random);
    ~Market() override;
    Market(const Market&) = delete;
    Market& operator=(const Market&) = delete;

    struct Listing {
        const GoodsDef* goods = nullptr;
        int buyPrice = 0;
        int sellPrice = 0;
        int quotaLeft = 0;
        bool canBuy = false;
        int stockLeft = 0;
    };

    Listing listingAt(const std::string& locationId, const std::string& goodsId) const;
    std::vector<Listing> listAt(const std::string& locationId) const;
    int buyPrice(const std::string& locationId, const std::string& goodsId) const;
    int sellPrice(const std::string& locationId, const std::string& goodsId) const;
    int quotaLeft(const std::string& locationId, const std::string& goodsId) const;
    int stockLeft(const std::string& locationId, const std::string& goodsId) const;
    int stockCapacity(const std::string& locationId, const std::string& goodsId) const;
    bool consumeQuota(const std::string& locationId, const std::string& goodsId, int quantity);

    void applyShock(const std::string& goodsId, double multiplier, int days);
    const char* trendArrow(const std::string& locationId, const std::string& goodsId) const;
    double trendValue(const std::string& locationId, const std::string& goodsId) const;

    void applyWeather(int weather);
    double rainFactor() const noexcept { return rainFactor_; }

    bool hasSpecial() const noexcept { return !specialGoods_.empty(); }
    const std::string& specialGoods() const noexcept { return specialGoods_; }
    const std::string& specialLoc() const noexcept { return specialLoc_; }
    bool isSpecial(const std::string& locationId, const std::string& goodsId) const;

    void onDayTick() override;
    void onWeekStart() override;
    void syncWeek(int week) noexcept { week_ = week > 0 ? week : 1; }

    void rollRumor(const std::string& source = "室友");
    void rollExtraRumor();
    int rumorCost() const noexcept { return settings_.rumorCost; }
    const std::vector<std::string>& rumorTexts() const noexcept { return news_.texts(); }
    const NewsSystem& news() const noexcept { return news_; }

    Json toJson() const override;
    void fromJson(const Json& value) override;

private:
    struct Prices {
        int buy = 1;
        int sell = 1;
    };
    Prices pricesAt(const std::string& locationId, const std::string& goodsId) const;
    int roundedPrice(double value) const;
    double midPrice(const std::string& locationId, const std::string& goodsId) const;
    double trendOf(const std::string& locationId, const std::string& goodsId) const;
    double noiseOf(const std::string& goodsId) const;
    double shockOf(const std::string& goodsId) const;
    int dailyLimitLeft(const std::string& locationId, const std::string& goodsId) const;
    void resetQuotas();
    void resetStock();
    void replenishStock();
    void rollDailySpecial();

    const ConfigManager& cfg_;
    Random& rng_;
    MarketSettings settings_;
    std::unique_ptr<IPriceModel> chain_;
    NewsSystem news_;
    int week_ = 1;
    double rainFactor_ = 1.0;
    std::string specialGoods_;
    std::string specialLoc_;
    std::map<std::string, std::map<std::string, double>> trend_;
    std::map<std::string, double> noiseMult_;
    std::map<std::string, std::pair<double, int>> shock_;
    std::map<std::string, std::map<std::string, int>> quota_;
    std::map<std::string, std::map<std::string, int>> stock_;
};
