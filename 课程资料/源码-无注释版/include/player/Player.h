#pragma once
#include <string>
#include <vector>

#include "core/DomainEvents.h"
#include "core/ISaveable.h"
#include "player/Energy.h"
#include "player/Inventory.h"
#include "player/StudySystem.h"
#include "player/Wallet.h"

class ConfigManager;

class Player : public ISaveable {
public:
    explicit Player(const ConfigManager& cfg);

    const Wallet& wallet() const { return wallet_; }
    Wallet& wallet() { return wallet_; }
    const Inventory& inventory() const { return inventory_; }
    Inventory& inventory() { return inventory_; }

    int studyScore() const { return study_.score(); }
    void addStudy(int delta) { study_.setScore(study_.score() + delta); }
    StudySystem& study() { return study_; }
    const StudySystem& study() const { return study_; }

    const EnergySystem& energy() const { return energy_; }
    EnergySystem& energy() { return energy_; }

    int stockSkill() const { return stockSkill_; }
    void addStockSkill(int delta) {
        stockSkill_ += delta;
        if (stockSkill_ < 0) stockSkill_ = 0;
        if (stockSkill_ > stockSkillMax_) stockSkill_ = stockSkillMax_;
    }

    void onTradeCompleted(const TradeCompletedEvent& e);
    const std::vector<std::string>& ledger() const { return ledger_; }

    void addIncomeWork(int v) { incWork_ += v; }
    void addIncomeTip(int v) { incTip_ += v; }
    void addIncomeMarketBuy(int v) { incMarketBuy_ += v; }
    void addIncomeMarketSell(int v) { incMarketSell_ += v; }
    void addIncomeStock(long long v) { incStock_ += v; }
    void addIncomeDiv(long long v) { incDiv_ += v; }
    long long incomeWork() const { return incWork_; }
    long long incomeTip() const { return incTip_; }
    long long incomeMarketBuy() const { return incMarketBuy_; }
    long long incomeMarketSell() const { return incMarketSell_; }
    long long incomeMarketNet() const { return incMarketSell_ - incMarketBuy_; }
    long long incomeStock() const { return incStock_; }
    long long incomeDiv() const { return incDiv_; }

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    Wallet wallet_;
    Inventory inventory_;
    EnergySystem energy_;
    StudySystem study_;
    int stockSkill_;
    int stockSkillMax_;
    std::vector<std::string> ledger_;
    long long incWork_ = 0;
    long long incTip_ = 0;
    long long incMarketBuy_ = 0;
    long long incMarketSell_ = 0;
    long long incStock_ = 0;
    long long incDiv_ = 0;
};
