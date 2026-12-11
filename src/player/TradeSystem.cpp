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

int TradeSystem::buyUnitPrice(const GameContext& ctx, const std::string& goodsId) const {
    int unit = ctx.market->buyPrice(ctx.locationId, goodsId);
    if (goodsId == "kaoyan_notes" && ctx.flags->has("senior_notes"))
        unit = std::max(1, static_cast<int>(unit * cfg_.balance().kaoyanDiscount));
    return unit;
}

int TradeSystem::bulkUnitPrice(int unit) const {
    return std::max(1, static_cast<int>(unit * cfg_.balance().bulkDiscountRate));
}

int TradeSystem::maxBuyQuantity(const GameContext& ctx, const std::string& goodsId) const {
    const GoodsDef* goods = cfg_.goods(goodsId);
    if (!goods) return 0;
    const int unit = buyUnitPrice(ctx, goodsId);
    const int cash = std::max(0, ctx.player->wallet().get());
    const int cap = std::min(ctx.market->quotaLeft(ctx.locationId, goodsId),
                             ctx.player->inventory().freeSlots() / goods->slots);
    const int maxBulk = std::min(cap, cash / bulkUnitPrice(unit));
    if (maxBulk >= cfg_.balance().bulkDiscountMinQty) return maxBulk;
    return std::min(cap, cash / unit);
}

TradeResult TradeSystem::buy(GameContext& ctx, const std::string& goodsId, int qty) const {
    const GoodsDef* g = cfg_.goods(goodsId);
    if (!g) return fail(TradeError::UnknownGoods, "没有这种商品: " + goodsId);
    if (qty <= 0) return fail(TradeError::InvalidCount, "数量必须为正");

    // 1) 地点：这里有没有卖
    const LocationDef* loc = cfg_.location(ctx.locationId);
    const bool soldHere =
        std::find(g->soldAt.begin(), g->soldAt.end(), ctx.locationId) != g->soldAt.end();
    if (!soldHere)
        return fail(TradeError::WrongLocation,
                    "「" + g->name + "」在" + (loc ? loc->name : ctx.locationId) + "没有卖");

    const int unit = buyUnitPrice(ctx, goodsId);
    const int unitFinal = qty >= cfg_.balance().bulkDiscountMinQty ? bulkUnitPrice(unit) : unit;
    const int stock = ctx.market->stockLeft(ctx.locationId, goodsId);
    const int quota = ctx.market->quotaLeft(ctx.locationId, goodsId);
    const int fit = ctx.player->inventory().freeSlots() / g->slots;
    const int maxQty = maxBuyQuantity(ctx, goodsId);
    if (qty > maxQty || qty > ctx.player->wallet().get() / unitFinal) {
        if (quota == maxQty) {
            const std::string why = stock == 0 ? "当前售罄，明天再看看" :
                                    stock == quota ? "可用库存不足" : "超过今日剩余限购";
            return fail(TradeError::QuotaExceeded,
                        why + "，最多可买 " + std::to_string(maxQty) + " 件", maxQty, unitFinal);
        }
        if (fit == maxQty)
            return fail(TradeError::NotEnoughSlot,
                        "背包空间不足，最多可买 " + std::to_string(maxQty) + " 件", maxQty, unitFinal);
        return fail(TradeError::NotEnoughCash,
                    "现金不足，最多可买 " + std::to_string(maxQty) + " 件", maxQty, unitFinal);
    }

    if (!ctx.market->consumeQuota(ctx.locationId, goodsId, qty))
        return fail(TradeError::QuotaExceeded, "可买量已变化，请刷新市场");
    const int total = unitFinal * qty;
    ctx.player->wallet().spend(total);
    ctx.player->addIncomeMarketBuy(total); // R10：市场买入支出
    ctx.player->inventory().add(goodsId, qty, static_cast<double>(unitFinal), g->slots);
    passMarketHour(ctx);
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

    int unit = ctx.market->sellPrice(ctx.locationId, goodsId);
    // 社交线加成：学姐内部票（演出门票卖出 +25%）
    if (goodsId == "show_ticket" && ctx.flags->has("inner_ticket"))
        unit = std::max(1, static_cast<int>(unit * cfg_.balance().innerTicketBonus));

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

int TradeSystem::estimatePortfolioValue(const GameContext& ctx) const {
    int value = 0;
    for (const auto& item : ctx.player->inventory().items()) {
        int best = 0;
        for (const auto& loc : cfg_.locations()) {
            int p = ctx.market->sellPrice(loc.id, item.goodsId);
            if (p > best) best = p;
        }
        value += best * item.qty;
    }
    return value;
}
