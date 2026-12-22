#pragma once
#include <string>
#include <vector>

#include "core/ConfigDefs.h"
#include "core/ISaveable.h"
#include "core/Random.h"
#include "player/TradeSystem.h"

class ConfigManager;
class GameContext;

struct StockBar {
    double o = 0;
    double h = 0;
    double l = 0;
    double c = 0;
    double v = 0;
};

struct StockBuyQuote {
    int shares = 0, value = 0, commission = 0, cash = 0, loan = 0;
    bool tooLarge = false;
};
struct StockSaleQuote {
    long long commission = 0, stamp = 0, proceeds = 0;
};
class StockSystem : public ISaveable {
public:
    StockSystem(const ConfigManager& cfg, Random& rng);

    void onTick(GameContext& ctx);
    void onNewDay(GameContext& ctx);
    long long chargeWeeklyInterest();
    double maybeDividend(GameContext& ctx);

    void applyExternalShock(GameContext& ctx, double mult);

    StockBuyQuote quoteBuy(int yuan) const;
    StockSaleQuote quoteSale(int shares, double price) const;
    int maxBuyBudget(int cash) const;
    long long weeklyInterest(long long debt) const;
    double principal() const { return principal_; }
    TradeResult buy(GameContext& ctx, int yuan);
    TradeResult sellAll(GameContext& ctx);
    TradeResult cycleLeverage();
    TradeResult setLeverage(int lev);

    double price() const;
    const std::vector<StockBar>& bars() const;
    int shares() const;
    double avgCost() const;
    double costBasis() const;
    long long loan() const;
    int leverage() const;
    double positionValue() const;
    double equity() const;
    double unrealizedPnl() const;
    int holdBars() const;
    int marginCallLevel() const;
    int circuitBreakerBars() const;
    const std::vector<int>& leverageOptions() const;
    double effectiveFailProb(const GameContext& ctx) const;
    const std::string& notice() const;

    int roundTrips() const;
    int wins() const;
    int losses() const;
    long long totalFees() const;
    long long realizedTotal() const;

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    void step(GameContext& ctx, double close, const StockBar& bar);
    void liquidate(GameContext& ctx);
    void rollRegime();

    const ConfigManager& cfg_;
    Random& rng_;
    Random stockRng_;
    double price_;
    std::vector<StockBar> bars_;
    int shares_ = 0;
    double costBasis_ = 0.0;
    double principal_ = 0.0;
    long long loan_ = 0;
    int leverageIndex_ = 0;
    std::string notice_;
    int regime_ = 1;
    int regimeBars_ = 10;
    int breaker_ = 0;
    int holdBars_ = 0;
    int roundTrips_ = 0;
    int wins_ = 0;
    int losses_ = 0;
    long long totalFees_ = 0;
    long long realizedTotal_ = 0;
};
