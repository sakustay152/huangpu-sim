#pragma once
#include <string>

#include "core/GameContext.h"
#include "economy/Market.h"
#include "player/TradeError.h"

struct TradeResult {
    bool ok = false;
    std::string msg;
    int amount = 0;

    TradeError code = TradeError::None;
    int unitPrice = 0;
    int maxQty = 0;
};

class TradeSystem {
public:
    explicit TradeSystem(const ConfigManager& cfg) : cfg_(cfg) {}

    TradeResult buy(GameContext& ctx, const std::string& goodsId, int qty) const;
    int maxBuyQuantity(const GameContext& ctx, const std::string& goodsId) const;
    int maxBuyQuantity(const GameContext& ctx, const Market::Listing& row) const;
    TradeResult sell(GameContext& ctx, const std::string& goodsId, int qty) const;

    int buyUnitPrice(const GameContext& ctx, const std::string& loc, const std::string& goodsId) const;
    int sellUnitPrice(const GameContext& ctx, const std::string& loc, const std::string& goodsId) const;
    std::vector<Market::Listing> listings(const GameContext& ctx) const;

    struct SaleOffer {
        int price = 0;
        std::string place;
    };
    SaleOffer bestSale(const GameContext& ctx, const std::string& goodsId) const;

    int estimatePortfolioValue(const GameContext& ctx) const;

private:
    TradeResult fail(TradeError c, const std::string& m,
                     int maxQty = 0, int unitPrice = 0) const;

    void passMarketHour(GameContext& ctx) const;

    int bulkUnitPrice(int unit) const;
    int adjustedBuy(const GameContext& ctx, const std::string& id, int price) const;
    int adjustedSell(const GameContext& ctx, const std::string& id, int price) const;
    Market::Listing buyQuote(const GameContext& ctx, const std::string& goodsId) const;

    const ConfigManager& cfg_;
};
