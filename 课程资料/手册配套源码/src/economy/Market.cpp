// B05  铁  从同一中间价得到买卖两种报价
// 市场依据当日状态修正价格，并区分商店卖给玩家和回收商品的报价。人物折扣由交易层继续处理。
// 自测  在同一天同一地点比较一件商品的买价和卖价。
#include "economy/Market.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include "core/ConfigManager.h"
#include "core/Random.h"
#include "economy/PriceModels.h"
#include "util/JsonUtil.h"

namespace {
constexpr double kMinShock = 0.20;
constexpr double kTrendArrowThreshold = 0.06;

MarketSettings loadMarketSettings(const ConfigManager& config) {
    MarketSettings settings;
    try {
        const Json data = ju::loadFile(config.dataDir() + "/balance.json");
        settings.minPrice = ju::getOr<double>(data, "minPrice", settings.minPrice);
        settings.maxPrice = ju::getOr<double>(data, "maxPrice", settings.maxPrice);
        settings.maxDailyChange = ju::getOr<double>(data, "maxDailyChange", settings.maxDailyChange);
        settings.maxWeeklyChange = ju::getOr<double>(data, "maxWeeklyChange", settings.maxWeeklyChange);
        settings.maxShockMultiplier = ju::getOr<double>(data, "maxShockMultiplier", settings.maxShockMultiplier);
        settings.maxShockDays = ju::getOr<int>(data, "maxShockDays", settings.maxShockDays);
        settings.dailySpecialDiscount = ju::getOr<double>(data, "dailySpecialDiscount", settings.dailySpecialDiscount);
        settings.rumorCost = ju::getOr<int>(data, "rumorCost", settings.rumorCost);
        settings.dailyStockReplenishRatio = ju::getOr<double>(data, "dailyStockReplenishRatio", settings.dailyStockReplenishRatio);
        settings.stockCapacityMultiplier = ju::getOr<double>(data, "stockCapacityMultiplier", settings.stockCapacityMultiplier);
    } catch (...) {
        // ConfigManager 已经负责 balance.json 的加载与检查；B 扩展字段缺失时采用安全默认值。
    }
    if (!std::isfinite(settings.minPrice)) settings.minPrice = 1.0;
    settings.minPrice = std::clamp(settings.minPrice, 1.0, 999999999.0);
    if (!std::isfinite(settings.maxPrice) || settings.maxPrice < settings.minPrice)
        settings.maxPrice = std::max(999999.0, settings.minPrice);
    settings.maxPrice = std::clamp(settings.maxPrice, settings.minPrice, 999999999.0);
    if (!std::isfinite(settings.maxDailyChange)) settings.maxDailyChange = 0.15;
    if (!std::isfinite(settings.maxWeeklyChange)) settings.maxWeeklyChange = 0.30;
    settings.maxDailyChange = std::clamp(settings.maxDailyChange, 0.0, 0.50);
    settings.maxWeeklyChange = std::clamp(settings.maxWeeklyChange, 0.0, 0.80);
    if (!std::isfinite(settings.maxShockMultiplier) || settings.maxShockMultiplier < 1.0)
        settings.maxShockMultiplier = 3.0;
    settings.maxShockMultiplier = std::clamp(settings.maxShockMultiplier, 1.0, 10.0);
    settings.maxShockDays = std::clamp(settings.maxShockDays, 1, 90);
    if (!std::isfinite(settings.dailySpecialDiscount)) settings.dailySpecialDiscount = 0.75;
    settings.dailySpecialDiscount = std::clamp(settings.dailySpecialDiscount, 0.10, 1.0);
    settings.rumorCost = std::clamp(settings.rumorCost, 0, 100000);
    if (!std::isfinite(settings.dailyStockReplenishRatio)) settings.dailyStockReplenishRatio = 0.20;
    settings.dailyStockReplenishRatio = std::clamp(settings.dailyStockReplenishRatio, 0.0, 1.0);
    if (!std::isfinite(settings.stockCapacityMultiplier)) settings.stockCapacityMultiplier = 3.0;
    settings.stockCapacityMultiplier = std::clamp(settings.stockCapacityMultiplier, 1.0, 10.0);
    return settings;
}

bool containsId(const std::vector<std::string>& values, const std::string& id) {
    return std::find(values.begin(), values.end(), id) != values.end();
}
}

Market::Market(const ConfigManager& config, Random& random)
    : cfg_(config), rng_(random), settings_(loadMarketSettings(config)),
      chain_(buildDefaultPriceChain(config.balance(), settings_.minPrice, settings_.maxPrice)),
      news_(config, random) {
    resetQuotas();
    resetStock();
}

Market::~Market() = default;

double Market::trendOf(const std::string& locationId, const std::string& goodsId) const {
    const auto locationIt = trend_.find(locationId);
    if (locationIt == trend_.end()) return 0.0;
    const auto goodsIt = locationIt->second.find(goodsId);
    return goodsIt == locationIt->second.end() ? 0.0 : goodsIt->second;
}

double Market::noiseOf(const std::string& goodsId) const {
    const auto it = noiseMult_.find(goodsId);
    return it == noiseMult_.end() ? 1.0 : it->second;
}

double Market::shockOf(const std::string& goodsId) const {
    const auto it = shock_.find(goodsId);
    return it == shock_.end() ? 1.0 : it->second.first;
}

double Market::trendValue(const std::string& locationId, const std::string& goodsId) const {
    return trendOf(locationId, goodsId);
}

void Market::applyWeather(int weather) {
    const double factor = cfg_.balance().umbrellaRainFactor;
    rainFactor_ = (weather == 1 && std::isfinite(factor) && factor > 0.0)
        ? std::clamp(factor, 1.0, 3.0) : 1.0;
}

void Market::rollDailySpecial() {
    // 每次抽取前先清空，避免没有候选组合时沿用昨天的特惠。
    specialGoods_.clear();
    specialLoc_.clear();
    std::vector<std::pair<std::string, std::string>> candidates;
    for (const auto& goods : cfg_.goods()) {
        for (const auto& locationId : goods.soldAt) {
            if (cfg_.location(locationId)) candidates.emplace_back(goods.id, locationId);
        }
    }
    if (candidates.empty()) return;
    const std::size_t index = static_cast<std::size_t>(rng_.next() % candidates.size());
    specialGoods_ = candidates[index].first;
    specialLoc_ = candidates[index].second;
}

double Market::midPrice(const std::string& locationId, const std::string& goodsId) const {
    const GoodsDef* goods = cfg_.goods(goodsId);
    const LocationDef* location = cfg_.location(locationId);
    if (!goods || !location || !chain_) return 1.0;

    const double trend = trendOf(locationId, goodsId);
    // 先生成 ±15% 的日噪声，再对“周趋势 × 日噪声”的合成倍率做 ±30% 钳制，
    // 避免两个因子相乘后突破分工文档中的单周累计波动范围。
    const double trendFactor = std::max(0.05, 1.0 + trend);
    const double combinedTrendNoise = std::clamp(trendFactor * noiseOf(goodsId),
                                                  1.0 - settings_.maxWeeklyChange,
                                                  1.0 + settings_.maxWeeklyChange);
    const double boundedNoise = combinedTrendNoise / trendFactor;
    const PriceContext context{*goods, *location, week_, trend, boundedNoise, shockOf(goodsId)};
    double mid = chain_->price(context);
    mid *= 1.0 + (week_ - 1) * cfg_.balance().marketInflationPerWeek;
    if (goodsId == "umbrella") mid *= rainFactor_;
    if (isSpecial(locationId, goodsId)) mid *= settings_.dailySpecialDiscount;
    if (!std::isfinite(mid)) return 1.0;
    return std::clamp(mid, settings_.minPrice, settings_.maxPrice);
}

int Market::roundedPrice(double value) const {
    const double bounded = std::clamp(value, settings_.minPrice, settings_.maxPrice);
    return static_cast<int>(std::round(bounded));
}

Market::Prices Market::pricesAt(const std::string& locationId, const std::string& goodsId) const {
    const auto* goods = cfg_.goods(goodsId);
    if (!goods || !cfg_.location(locationId)) return {};

    // 中间价 100、价差 8% 时，玩家买入付 108，卖出收 92。两种价格共用这一个中间价。
    const double mid = midPrice(locationId, goodsId);
    const double spread = std::clamp(goods->spread, 0.0, 0.95);
    return {roundedPrice(mid * (1.0 + spread)), roundedPrice(mid * (1.0 - spread))};
}

int Market::buyPrice(const std::string& locationId, const std::string& goodsId) const {
    return pricesAt(locationId, goodsId).buy;
}

int Market::sellPrice(const std::string& locationId, const std::string& goodsId) const {
    return pricesAt(locationId, goodsId).sell;
}

Market::Listing Market::listingAt(const std::string& locationId, const std::string& goodsId) const {
    Listing row;
    const auto* goods = cfg_.goods(goodsId);
    if (!goods || !cfg_.location(locationId)) return row;

    const Prices prices = pricesAt(locationId, goodsId);
    row.goods = goods;
    row.buyPrice = prices.buy;
    row.sellPrice = prices.sell;
    row.canBuy = containsId(goods->soldAt, locationId);
    if (row.canBuy) {
        row.stockLeft = stockLeft(locationId, goodsId);
        row.quotaLeft = std::min(row.stockLeft, dailyLimitLeft(locationId, goodsId));
    }
    return row;
}

std::vector<Market::Listing> Market::listAt(const std::string& locationId) const {
    std::vector<Listing> rows;
    if (!cfg_.location(locationId)) return rows;
    rows.reserve(cfg_.goods().size());
    for (const auto& goods : cfg_.goods()) rows.push_back(listingAt(locationId, goods.id));
    return rows;
}

// B06  铁  分别约束库存和每日限购
// 货架和限额各有剩余数，可买量先取较小值。成交前同时验证两项，通过后才分别扣减。
// 自测  库存二十三、限额七，买一本后检查二十二与六。
int Market::stockCapacity(const std::string& locationId, const std::string& goodsId) const {
    const GoodsDef* goods = cfg_.goods(goodsId);
    if (!goods || !cfg_.location(locationId) || !containsId(goods->soldAt, locationId)) return 0;
    const double raw = std::ceil(goods->limitPerDay * settings_.stockCapacityMultiplier);
    return static_cast<int>(std::min(raw, 1000000.0));
}

int Market::stockLeft(const std::string& locationId, const std::string& goodsId) const {
    const int capacity = stockCapacity(locationId, goodsId);
    if (capacity <= 0) return 0;
    const auto locationIt = stock_.find(locationId);
    if (locationIt == stock_.end()) return capacity;
    const auto goodsIt = locationIt->second.find(goodsId);
    return goodsIt == locationIt->second.end() ? capacity : std::clamp(goodsIt->second, 0, capacity);
}

// 今天还允许买几件？没有扣过时，用商品配置中的每日限额。
int Market::dailyLimitLeft(const std::string& locationId, const std::string& goodsId) const {
    const GoodsDef* goods = cfg_.goods(goodsId);
    if (!goods || !cfg_.location(locationId) || !containsId(goods->soldAt, locationId)) return 0;
    const auto location = quota_.find(locationId);
    // 如果还没有这个地点的限购记录，先看配置。二手教材每天最多买 8 本。
    if (location == quota_.end()) return goods->limitPerDay;
    const auto item = location->second.find(goodsId);
    if (item == location->second.end()) return goods->limitPerDay;
    // 有记录就读今天剩下的名额。买过 1 本时，还剩 7。
    return std::max(0, item->second);
}

int Market::quotaLeft(const std::string& locationId, const std::string& goodsId) const {
    // min 取较小的数。名额剩 7，货架上有 23，最多能买 7 本。这里只算数。
    return std::min(dailyLimitLeft(locationId, goodsId), stockLeft(locationId, goodsId));
}

bool Market::consumeQuota(const std::string& locationId, const std::string& goodsId, int quantity) {
    if (quantity <= 0) return false;
    const int limit = dailyLimitLeft(locationId, goodsId);
    const int stock = stockLeft(locationId, goodsId);
    // 想买 8 本，8 大于 7。交回 false 表示拒绝，下方的两次减法一次也不会做。
    if (quantity > limit || quantity > stock) return false;

    // 改买 1 本，检查通过。先把今天的名额从 7 改为 6。
    quota_[locationId][goodsId] = limit - quantity;
    // 再把货架上的书从 23 本改成 22 本。限额和库存是两笔不同的记录。
    stock_[locationId][goodsId] = stock - quantity;
    return true;
}

void Market::applyShock(const std::string& goodsId, double multiplier, int days) {
    if (!cfg_.goods(goodsId)) return;
    if (!std::isfinite(multiplier)) multiplier = 1.0;
    multiplier = std::clamp(multiplier, kMinShock, settings_.maxShockMultiplier);
    days = std::clamp(days, 1, settings_.maxShockDays);
    shock_[goodsId] = {multiplier, days};
}

void Market::onDayTick() {
    const double configuredNoise = std::isfinite(cfg_.balance().noiseAmp)
        ? std::max(0.0, cfg_.balance().noiseAmp) : 0.0;
    const double amplitude = std::clamp(std::min(configuredNoise, settings_.maxDailyChange), 0.0, 0.5);
    for (const auto& goods : cfg_.goods()) {
        noiseMult_[goods.id] = std::clamp(1.0 + rng_.uniform(-amplitude, amplitude), 0.5, 1.5);
    }
    for (auto it = shock_.begin(); it != shock_.end();) {
        --it->second.second;
        if (it->second.second <= 0) it = shock_.erase(it);
        else ++it;
    }
    replenishStock();
    resetQuotas();
    rollDailySpecial();
}

void Market::resetQuotas() {
    quota_.clear();
    for (const auto& goods : cfg_.goods()) {
        for (const auto& locationId : goods.soldAt) {
            if (cfg_.location(locationId)) quota_[locationId][goods.id] = goods.limitPerDay;
        }
    }
}

void Market::resetStock() {
    stock_.clear();
    for (const auto& goods : cfg_.goods()) {
        for (const auto& locationId : goods.soldAt) {
            if (cfg_.location(locationId))
                stock_[locationId][goods.id] = stockCapacity(locationId, goods.id);
        }
    }
}

void Market::replenishStock() {
    if (settings_.dailyStockReplenishRatio <= 0.0) return;
    for (const auto& goods : cfg_.goods()) {
        for (const auto& locationId : goods.soldAt) {
            const int capacity = stockCapacity(locationId, goods.id);
            if (capacity <= 0) continue;
            const int refill = static_cast<int>(std::ceil(capacity * settings_.dailyStockReplenishRatio));
            const int current = stockLeft(locationId, goods.id);
            stock_[locationId][goods.id] = std::min(capacity, current + refill);
        }
    }
}

void Market::onWeekStart() {
    const double configuredTrend = std::isfinite(cfg_.balance().trendAmp)
        ? std::max(0.0, cfg_.balance().trendAmp) : 0.0;
    const double amplitude = std::clamp(std::min(configuredTrend, settings_.maxWeeklyChange), 0.0, 0.8);
    for (const auto& location : cfg_.locations()) {
        for (const auto& goods : cfg_.goods()) {
            double trend = rng_.uniform(-amplitude, amplitude);
            trend = news_.influenceTrend(goods.id, trend, amplitude, week_);
            trend_[location.id][goods.id] = std::clamp(trend, -0.8, 0.8);
        }
    }
    news_.consumePending();
}

void Market::rollRumor(const std::string& source) {
    news_.rollRumor(week_, source);
}

void Market::rollExtraRumor() {
    news_.appendFriendTip();
}

bool Market::isSpecial(const std::string& locationId, const std::string& goodsId) const {
    return !specialGoods_.empty() && locationId == specialLoc_ && goodsId == specialGoods_;
}

const char* Market::trendArrow(const std::string& locationId, const std::string& goodsId) const {
    const double trend = trendOf(locationId, goodsId);
    if (trend > kTrendArrowThreshold) return "▲";
    if (trend < -kTrendArrowThreshold) return "▼";
    return "─";
}

// B07  铁  读回每天的市场状态
// 保存时记录动态价格因素、库存、限额及临时影响。恢复时根据有效配置核对数据，避免读档造成无意补货。
// 自测  买一本再保存，读回后比较前后库存和限额。
// 保存市场资料的函数从这里开始。
Json Market::toJson() const {
    Json trends = Json::object();
    // 按地点逐个整理已有的变化记录。
    for (const auto& location : trend_) {
        Json items = Json::object();
        for (const auto& goods : location.second) items[goods.first] = goods.second;
        // 把一个地点整理好的资料放到它自己的名字下面。
        trends[location.first] = items;
    }
    Json noise = Json::object();
    for (const auto& item : noiseMult_) noise[item.first] = item.second;
    Json shocks = Json::array();
    for (const auto& item : shock_) {
        shocks.push_back(Json{{"goods", item.first}, {"mult", item.second.first}, {"days", item.second.second}});
    }
    Json quotas = Json::object();
    for (const auto& location : quota_) {
        Json items = Json::object();
        for (const auto& goods : location.second) items[goods.first] = goods.second;
        quotas[location.first] = items;
    }
    Json stocks = Json::object();
    for (const auto& location : stock_) {
        Json items = Json::object();
        for (const auto& goods : location.second) items[goods.first] = goods.second;
        stocks[location.first] = items;
    }
    Json rumorTexts = Json::array();
    for (const auto& line : news_.texts()) rumorTexts.push_back(line);
    Json legacyPending = nullptr;
    if (news_.pending()) {
        legacyPending = Json{{"goods", news_.pending()->goodsId}, {"up", news_.pending()->expectedUp}};
    }
    return Json{
        {"week", week_}, {"rainFactor", rainFactor_},
        {"trend", trends}, {"noise", noise}, {"shock", shocks}, {"quota", quotas}, {"stock", stocks},
        {"pendingRumor", legacyPending}, {"rumorTexts", rumorTexts},
        {"news", news_.toJson()}, {"specialGoods", specialGoods_}, {"specialLoc", specialLoc_}
    };
}

void Market::fromJson(const Json& value) {
    // 读回时，资料的外层格式不合要求就停止恢复市场。
    if (!value.is_object()) return;
    // 对读进的周数与 1 取较大值。若读到 0，就留下 1。
    week_ = std::max(1, ju::getOr<int>(value, "week", week_));
    const double savedRainFactor = ju::getOr<double>(value, "rainFactor", 1.0);
    rainFactor_ = std::isfinite(savedRainFactor) ? std::clamp(savedRainFactor, 1.0, 3.0) : 1.0;

    trend_.clear();
    const auto trendIt = value.find("trend");
    if (trendIt != value.end() && trendIt->is_object()) {
        for (auto locationIt = trendIt->begin(); locationIt != trendIt->end(); ++locationIt) {
            if (!cfg_.location(locationIt.key()) || !locationIt.value().is_object()) continue;
            for (auto goodsIt = locationIt.value().begin(); goodsIt != locationIt.value().end(); ++goodsIt) {
                if (!cfg_.goods(goodsIt.key()) || !goodsIt.value().is_number()) continue;
                {
                    const double savedTrend = goodsIt.value().get<double>();
                    if (std::isfinite(savedTrend))
                        trend_[locationIt.key()][goodsIt.key()] = std::clamp(savedTrend, -settings_.maxWeeklyChange, settings_.maxWeeklyChange);
                }
            }
        }
    }

    noiseMult_.clear();
    for (const auto& goods : cfg_.goods()) noiseMult_[goods.id] = 1.0;
    const auto noiseIt = value.find("noise");
    if (noiseIt != value.end() && noiseIt->is_object()) {
        for (auto it = noiseIt->begin(); it != noiseIt->end(); ++it) {
            if (cfg_.goods(it.key()) && it.value().is_number()) {
                const double savedNoise = it.value().get<double>();
                if (std::isfinite(savedNoise))
                    noiseMult_[it.key()] = std::clamp(savedNoise, 1.0 - settings_.maxDailyChange, 1.0 + settings_.maxDailyChange);
            }
        }
    }

    shock_.clear();
    const auto shockIt = value.find("shock");
    if (shockIt != value.end() && shockIt->is_array()) {
        for (const auto& item : *shockIt) {
            const std::string goodsId = ju::getOr<std::string>(item, "goods", "");
            if (!cfg_.goods(goodsId)) continue;
            const double rawMult = ju::getOr<double>(item, "mult", 1.0);
            const double mult = std::isfinite(rawMult)
                ? std::clamp(rawMult, kMinShock, settings_.maxShockMultiplier) : 1.0;
            const int days = std::clamp(ju::getOr<int>(item, "days", 1), 1, settings_.maxShockDays);
            shock_[goodsId] = {mult, days};
        }
    }

    resetQuotas();
    resetStock();
    const auto stockIt = value.find("stock");
    if (stockIt != value.end() && stockIt->is_object()) {
        for (auto locationIt = stockIt->begin(); locationIt != stockIt->end(); ++locationIt) {
            if (!cfg_.location(locationIt.key()) || !locationIt.value().is_object()) continue;
            for (auto goodsIt = locationIt.value().begin(); goodsIt != locationIt.value().end(); ++goodsIt) {
                const int capacity = stockCapacity(locationIt.key(), goodsIt.key());
                if (capacity <= 0 || !goodsIt.value().is_number_integer()) continue;
                try { stock_[locationIt.key()][goodsIt.key()] = std::clamp(goodsIt.value().get<int>(), 0, capacity); }
                catch (...) { /* 忽略损坏库存字段，保留满库存默认值 */ }
            }
        }
    }
    const auto quotaIt = value.find("quota");
    if (quotaIt != value.end() && quotaIt->is_object()) {
        for (auto locationIt = quotaIt->begin(); locationIt != quotaIt->end(); ++locationIt) {
            if (!cfg_.location(locationIt.key()) || !locationIt.value().is_object()) continue;
            for (auto goodsIt = locationIt.value().begin(); goodsIt != locationIt.value().end(); ++goodsIt) {
                const GoodsDef* goods = cfg_.goods(goodsIt.key());
                if (!goods || !containsId(goods->soldAt, locationIt.key()) || !goodsIt.value().is_number_integer()) continue;
                try {
                    quota_[locationIt.key()][goodsIt.key()] = std::clamp(goodsIt.value().get<int>(), 0, goods->limitPerDay);
                } catch (...) { /* 损坏的额度字段保留每日默认额度 */ }
            }
        }
    }

    const auto newsIt = value.find("news");
    if (newsIt != value.end() && newsIt->is_object()) {
        news_.fromJson(*newsIt);
    } else {
        const Json pending = value.contains("pendingRumor") ? value["pendingRumor"] : Json(nullptr);
        const Json texts = value.contains("rumorTexts") ? value["rumorTexts"] : Json::array();
        news_.restoreLegacy(pending, texts, week_);
    }

    specialGoods_ = ju::getOr<std::string>(value, "specialGoods", "");
    specialLoc_ = ju::getOr<std::string>(value, "specialLoc", "");
    const GoodsDef* special = cfg_.goods(specialGoods_);
    if (!special || !cfg_.location(specialLoc_) || !containsId(special->soldAt, specialLoc_)) {
        specialGoods_.clear();
        specialLoc_.clear();
    }
}
