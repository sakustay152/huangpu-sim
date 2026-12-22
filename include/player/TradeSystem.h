// 功能导读  跟踪一笔订单时标出第一次修改状态的位置。此前的询价和容量检查都可能导致提前返回。
// 配套文件  src/player/TradeSystem.cpp
//
// C06  玺  用一次报价核对购买上限
// 把限额和背包能装的数量取较小值，再检查预算是否满足批量折扣门槛。下单和最大数量查询共用同一段计算。
// 自测  比较四件和五件的单价，验证失败时库存、余额和背包都不变。
#pragma once
// ============================================================
// [player/TradeSystem] 交易系统（组员 C 主责；A 集成最小版）
// 分工 7.4：买入/卖出校验（钱、容量、限购、地点），返回 TradeResult
// 说明失败原因，不用异常做流程控制。交易成功发布 TradeCompletedEvent。
// 社交线折扣也在这里结算（flag 驱动：学长资料 9 折、学姐内部票加成）。
// ============================================================
#include <string>

#include "core/GameContext.h"
#include "economy/Market.h"
#include "player/TradeError.h"

struct TradeResult {
    bool ok = false;
    std::string msg;
    int amount = 0; // 成交总额（正数）

    TradeError code = TradeError::None;
    int unitPrice = 0; // 单价（失败时也给报价，方便 UI 提示差额）
    // maxQty 让界面知道本次最多能买多少件。
    int maxQty = 0;    // 本次最多能成交多少（失败时给 UI "最多 X 件"）
};

class TradeSystem {
public:
    explicit TradeSystem(const ConfigManager& cfg) : cfg_(cfg) {}

    TradeResult buy(GameContext& ctx, const std::string& goodsId, int qty) const;
    int maxBuyQuantity(const GameContext& ctx, const std::string& goodsId) const;
    // 画按钮时用屏幕刚查到的那一行。提交购买时必须重新读取当时的市场。
    int maxBuyQuantity(const GameContext& ctx, const Market::Listing& row) const;
    TradeResult sell(GameContext& ctx, const std::string& goodsId, int qty) const;

    // 把人物支线带来的优惠算进报价。界面、模拟器和实际成交共用这套算法。
    int buyUnitPrice(const GameContext& ctx, const std::string& loc, const std::string& goodsId) const;
    int sellUnitPrice(const GameContext& ctx, const std::string& loc, const std::string& goodsId) const;
    std::vector<Market::Listing> listings(const GameContext& ctx) const;

    struct SaleOffer {
        int price = 0;
        std::string place;
    };
    SaleOffer bestSale(const GameContext& ctx, const std::string& goodsId) const;

    // 期末估值：背包按各地最高卖价估算（模拟器/结局判定/结局页共用）
    int estimatePortfolioValue(const GameContext& ctx) const;

private:
    // 统一的失败构造：业务分支只传 code/msg/maxQty/unitPrice
    TradeResult fail(TradeError c, const std::string& m,
                     int maxQty = 0, int unitPrice = 0) const;

    // v2 时间系统：成交一趟市场要花时间（买/卖各 tradeHours 小时）
    void passMarketHour(GameContext& ctx) const;

    int bulkUnitPrice(int unit) const;
    int adjustedBuy(const GameContext& ctx, const std::string& id, int price) const;
    int adjustedSell(const GameContext& ctx, const std::string& id, int price) const;
    Market::Listing buyQuote(const GameContext& ctx, const std::string& goodsId) const;

    const ConfigManager& cfg_;
};
