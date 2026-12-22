// C06  玺  用一次报价核对购买上限
// 把限额和背包能装的数量取较小值，再检查预算是否满足批量折扣门槛。下单和最大数量查询共用同一段计算。
// 自测  比较四件和五件的单价，验证失败时库存、余额和背包都不变。
#include "player/TradeSystem.h"

#include <algorithm>

#include "core/ConfigManager.h"
#include "core/DomainEvents.h"
#include "core/EventBus.h"
#include "economy/Market.h"
#include "player/Inventory.h"
#include "player/Player.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"

void TradeSystem::passMarketHour(GameContext& ctx) const {
    ctx.time->spendHours(ctx.config.balance().tradeHours, "市场");
}

TradeResult TradeSystem::fail(TradeError c, const std::string& m,
                              int maxQty, int unitPrice) const {
    TradeResult r;
    r.ok = false;
    r.msg = m;
    r.code = c;
    r.maxQty = maxQty;
    r.unitPrice = unitPrice;
    return r;
}

// 商店报出基础价。玩家有没有完成任务，由交易系统在报价上处理一次。
int TradeSystem::adjustedBuy(const GameContext& ctx, const std::string& id, int price) const {
    if (id == "kaoyan_notes" && ctx.flags->has("senior_notes"))
        return std::max(1, static_cast<int>(price * cfg_.balance().kaoyanDiscount));
    return price;
}

int TradeSystem::adjustedSell(const GameContext& ctx, const std::string& id, int price) const {
    if (id == "show_ticket" && ctx.flags->has("inner_ticket"))
        return std::max(1, static_cast<int>(price * cfg_.balance().innerTicketBonus));
    return price;
}

int TradeSystem::buyUnitPrice(const GameContext& ctx, const std::string& loc, const std::string& id) const {
    return adjustedBuy(ctx, id, ctx.market->buyPrice(loc, id));
}

int TradeSystem::sellUnitPrice(const GameContext& ctx, const std::string& loc, const std::string& id) const {
    return adjustedSell(ctx, id, ctx.market->sellPrice(loc, id));
}

int TradeSystem::bulkUnitPrice(int unit) const {
    return std::max(1, static_cast<int>(unit * cfg_.balance().bulkDiscountRate));
}

Market::Listing TradeSystem::buyQuote(const GameContext& ctx, const std::string& goodsId) const {
    auto row = ctx.market->listingAt(ctx.locationId, goodsId);
    if (row.canBuy) row.buyPrice = adjustedBuy(ctx, goodsId, row.buyPrice);
    return row;
}

int TradeSystem::maxBuyQuantity(const GameContext& ctx, const std::string& goodsId) const {
    return maxBuyQuantity(ctx, buyQuote(ctx, goodsId));
}

int TradeSystem::maxBuyQuantity(const GameContext& ctx, const Market::Listing& row) const {
    if (!row.canBuy || !row.goods || row.buyPrice <= 0 || row.goods->slots <= 0) return 0;
    // 店里还卖 7 本，背包能放 4 本，最多只可能买 4 本。此时不能按 5 本起的折扣算。
    const int fit = ctx.player->inventory().freeSlots() / row.goods->slots;
    const int capacity = std::min(row.quotaLeft, fit);
    const int cash = std::max(0, ctx.player->wallet().get());
    const int bulk = std::min(capacity, cash / bulkUnitPrice(row.buyPrice));
    if (bulk >= cfg_.balance().bulkDiscountMinQty) return bulk;
    return std::min(capacity, cash / row.buyPrice);
}

TradeResult TradeSystem::buy(GameContext& ctx, const std::string& goodsId, int qty) const {
    const auto row = buyQuote(ctx, goodsId);
    const auto* g = row.goods;
    if (!g) return fail(TradeError::UnknownGoods, "没有这种商品: " + goodsId);
    if (qty <= 0) return fail(TradeError::InvalidCount, "数量必须为正");
    if (!row.canBuy) {
        const auto* loc = cfg_.location(ctx.locationId);
        return fail(TradeError::WrongLocation,
                    "「" + g->name + "」在" + (loc ? loc->name : ctx.locationId) + "没有卖");
    }

    // 同一张报价既给出单买价格，也用于计算最多能买几件。检查期间不改游戏数据。
    const int unit = row.buyPrice;
    const int unitFinal = qty >= cfg_.balance().bulkDiscountMinQty ? bulkUnitPrice(unit) : unit;
    const int maxQty = maxBuyQuantity(ctx, row);
    // 能买 5 本打折书，不一定付得起 4 本原价书。还要按本次的实际单价核对现金。
    if (qty > maxQty || qty > ctx.player->wallet().get() / unitFinal) {
        const auto limit = "，最多可买 " + std::to_string(maxQty) + " 件";
        if (row.quotaLeft == maxQty) {
            std::string why = "超过今日剩余限购";
            if (row.stockLeft == 0) why = "当前售罄，明天再看看";
            else if (row.stockLeft == row.quotaLeft) why = "可用库存不足";
            return fail(TradeError::QuotaExceeded, why + limit, maxQty, unitFinal);
        }
        if (ctx.player->inventory().freeSlots() / g->slots == maxQty)
            return fail(TradeError::NotEnoughSlot, "背包空间不足" + limit, maxQty, unitFinal);
        return fail(TradeError::NotEnoughCash, "现金不足" + limit, maxQty, unitFinal);
    }

    // 到这里还要确认库存与限购名额够用，确认成功才会扣掉名额与库存。
    if (!ctx.market->consumeQuota(ctx.locationId, goodsId, qty))
        return fail(TradeError::QuotaExceeded, "可买量已变化，请刷新市场");
    // 将成交单价乘以数量。单价 40，买 1 本，共 40。
    const int total = unitFinal * qty;
    // 从钱包扣 40。原有 3000，现在是 2960。
    ctx.player->wallet().spend(total);
    ctx.player->addIncomeMarketBuy(total); // R10：市场买入支出
    // 把书放进背包。
    ctx.player->inventory().add(goodsId, qty, static_cast<double>(unitFinal), g->slots);
    // 让时钟按交易耗时往前走。
    passMarketHour(ctx);
    // 发出成交消息，让账本知道刚才买了书。
    ctx.bus.publish(TradeCompletedEvent{goodsId, qty, total, true});

    TradeResult r;
    r.ok = true;
    r.msg = "买入「" + g->name + "」x" + std::to_string(qty) +
            "，支出 ¥" + std::to_string(total) +
            (unitFinal < unit ? "（含大宗折扣）" : "");
    r.amount = total;
    r.unitPrice = unitFinal;
    r.maxQty = qty;          // 成功时也填，UI 可以统一显示
    return r;
}

TradeResult TradeSystem::sell(GameContext& ctx, const std::string& goodsId, int qty) const {
    const GoodsDef* g = cfg_.goods(goodsId);
    if (!g) return fail(TradeError::UnknownGoods, "没有这种商品: " + goodsId);
    if (qty <= 0) return fail(TradeError::InvalidCount, "数量必须为正");

    const Inventory::Item* item = ctx.player->inventory().find(goodsId);
    if (!item)
        return fail(TradeError::NotOwned, "背包里没有「" + g->name + "」");

    const int unit = sellUnitPrice(ctx, ctx.locationId, goodsId);

    if (qty > item->qty)
        return fail(TradeError::NotOwned,
                    "你只有 " + std::to_string(item->qty) + " 件「" + g->name + "」",
                    item->qty, unit);

    const int total = unit * qty;
    const double costBasis = item->avgCost * qty;   // 必须在 remove 之前取
    ctx.player->wallet().add(total);
    ctx.player->addIncomeMarketSell(total); // R10：市场卖出回款
    ctx.player->inventory().remove(goodsId, qty);
    passMarketHour(ctx); // 成交一趟市场：1 小时
    ctx.bus.publish(TradeCompletedEvent{goodsId, qty, total, false});

    const long long profit = static_cast<long long>(total) - static_cast<long long>(costBasis);
    TradeResult r;
    r.ok = true;
    r.msg = "卖出「" + g->name + "」x" + std::to_string(qty) +
            "，收入 ¥" + std::to_string(total);
    if (profit >= 0) r.msg += "（盈利 ¥" + std::to_string(profit) + "）";
    else             r.msg += "（亏损 ¥" + std::to_string(-profit) + "）";
    r.amount = total;
    r.unitPrice = unit;
    r.maxQty = qty;
    return r;
}

// 估值和模拟器共用同一条规则。两个地点报价相同，保留配置中靠前的那个。
TradeSystem::SaleOffer TradeSystem::bestSale(const GameContext& ctx, const std::string& goodsId) const {
    SaleOffer best;
    for (const auto& loc : cfg_.locations()) {
        const int price = sellUnitPrice(ctx, loc.id, goodsId);
        if (price > best.price) best = {price, loc.id};
    }
    return best;
}

int TradeSystem::estimatePortfolioValue(const GameContext& ctx) const {
    int value = 0;
    for (const auto& item : ctx.player->inventory().items())
        value += bestSale(ctx, item.goodsId).price * item.qty;
    return value;
}

std::vector<Market::Listing> TradeSystem::listings(const GameContext& ctx) const {
    auto rows = ctx.market->listAt(ctx.locationId);
    for (auto& row : rows) {
        // 原始价格已经在这一行里。陈默的资料优惠把 42 元改为 37 元，无需再向市场询价。
        const auto& id = row.goods->id;
        if (row.canBuy) row.buyPrice = adjustedBuy(ctx, id, row.buyPrice);
        row.sellPrice = adjustedSell(ctx, id, row.sellPrice);
    }
    return rows;
}
