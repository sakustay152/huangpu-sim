// 功能导读  追一行货架时分三步看。pricesAt 给价格，listingAt 补齐库存与限购，consumeQuota 在真正成交时写回。
// 配套文件  src/economy/Market.cpp
//
// B05  铁  从同一中间价得到买卖两种报价
// 市场依据当日状态修正价格，并区分商店卖给玩家和回收商品的报价。人物折扣由交易层继续处理。
// 自测  在同一天同一地点比较一件商品的买价和卖价。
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

// 市场行情：每个地点×商品维护趋势/价格/限购/事件冲击，价格由 IPriceModel 装饰器链计算。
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
        // 这格放玩家买入一件商品要付的钱。
        int buyPrice = 0;
        // 下一格放玩家卖出一件能收到的钱。
        int sellPrice = 0;
        int quotaLeft = 0;
        bool canBuy = false;
        int stockLeft = 0;
    };

    // 取一行或整张价目表。两者共用同一套计算，单独取一行无需遍历其他商品。
    Listing listingAt(const std::string& locationId, const std::string& goodsId) const;
    std::vector<Listing> listAt(const std::string& locationId) const;
    int buyPrice(const std::string& locationId, const std::string& goodsId) const;
    int sellPrice(const std::string& locationId, const std::string& goodsId) const;
    int quotaLeft(const std::string& locationId, const std::string& goodsId) const;
    int stockLeft(const std::string& locationId, const std::string& goodsId) const;
    int stockCapacity(const std::string& locationId, const std::string& goodsId) const;
    // 成交时调用：同时扣减该地点的每日限购额度和市场库存。
    bool consumeQuota(const std::string& locationId, const std::string& goodsId, int quantity);

    // 事件系统调用：对商品施加限时价格冲击，mult 会在实现中被安全钳制。
    void applyShock(const std::string& goodsId, double multiplier, int days);
    const char* trendArrow(const std::string& locationId, const std::string& goodsId) const;
    double trendValue(const std::string& locationId, const std::string& goodsId) const;

    // weather == 1 表示雨天，其余值按非雨天处理。
    void applyWeather(int weather);
    double rainFactor() const noexcept { return rainFactor_; }

    // 当日一个地点×商品组合按 dailySpecialDiscount 折扣；下一次 onDayTick 时重新抽取。
    bool hasSpecial() const noexcept { return !specialGoods_.empty(); }
    const std::string& specialGoods() const noexcept { return specialGoods_; }
    const std::string& specialLoc() const noexcept { return specialLoc_; }
    bool isSpecial(const std::string& locationId, const std::string& goodsId) const;

    // ITimeListener：一天推进时刷新噪声/冲击/限购；新周开始刷新趋势。
    void onDayTick() override;
    void onWeekStart() override;
    void syncWeek(int week) noexcept { week_ = week > 0 ? week : 1; }

    // 每周生成一条免费室友情报；额外情报由调用方处理费用。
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
