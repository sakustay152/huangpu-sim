#include "actions/Commands.h"

#include <algorithm>

#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "events/Effect.h"
#include "player/JobSystem.h"
#include "player/Player.h"
#include "player/StudySystem.h"
#include "player/TradeSystem.h"
#include "story/NpcSystem.h"
#include "time/TimeSystem.h"
#include "util/StringUtils.h"

ActionResult MoveCommand::execute(GameContext& ctx) const {
    const BalanceDef& b = ctx.config.balance();
    const LocationDef* to = ctx.config.location(to_);
    if (!to) return ActionResult::rejected("没有这个地方: " + to_);
    if (to->id == ctx.locationId) return ActionResult::rejected("你已经在这里了");
    const bool raining = ctx.time->weather() == 1;
    const int cost = b.moveStamina + (raining ? b.rainMoveStaminaExtra : 0);
    if (!ctx.player->energy().spend(cost))
        return ActionResult::rejected("体力不支，走不动了……（移动需要 " + std::to_string(cost) +
                              " 点体力" + (raining ? "，雨天路滑更费劲" : "") + "，回宿舍睡一觉）");
    ctx.time->spendHours(b.moveHours, "移动");
    ctx.locationId = to->id;
    return ActionResult::timed("移动到【" + to->name + "】（体力 -" + std::to_string(cost) +
                            " · " + std::to_string(b.moveHours) + " 小时）：" + to->desc);
}

ActionResult WorkCommand::execute(GameContext& ctx) const {
    const BalanceDef& b = ctx.config.balance();
    const JobResult r = JobSystem(ctx.config).work(ctx);
    if (!r.ok) return ActionResult::rejected(r.msg);
    ctx.time->spendHours(b.workHours, "打工");
    std::string msg = r.msg + "（连轴 " + std::to_string(b.workHours) + " 小时班）";
    if (ctx.rng.chance(0.15)) {
        const int tip = ctx.rng.range(20, 50);
        ctx.player->wallet().add(tip);
        msg += "｜有小客人多给了 ¥" + std::to_string(tip) + " 小费！";
    }
    return ActionResult::timed(msg);
}

std::unique_ptr<MarketTradeCommand> MarketTradeCommand::fromInput(
    const GameContext& ctx, const std::string& input, std::string& error) {
    const auto tokens = strutil::split(strutil::toLower(input));
    if (tokens.size() < 2 || tokens.size() > 3 || (tokens[0] != "b" && tokens[0] != "s")) {
        error = "输入格式：b <序号> [数量|max] 或 s <序号> [数量|max]";
        return nullptr;
    }
    const auto index = strutil::parseInt(tokens[1]);
    const auto& goods = ctx.config.goods();
    if (!index || *index < 1 || *index > static_cast<int>(goods.size()) || !ctx.config.location(ctx.locationId)) {
        error = "请输入有效商品序号";
        return nullptr;
    }

    std::optional<int> quantity = 1;
    if (tokens.size() == 3) {
        if (tokens[2] == "max") quantity.reset();
        else {
            quantity = strutil::parseInt(tokens[2]);
            if (!quantity || *quantity <= 0) {
                error = "数量须为正整数或 max";
                return nullptr;
            }
        }
    }
    const auto side = tokens[0] == "b" ? MarketSide::Buy : MarketSide::Sell;
    return std::make_unique<MarketTradeCommand>(side, goods[*index - 1].id, quantity);
}

int MarketTradeCommand::requestedQuantity(const GameContext& ctx) const {
    if (quantity_) return *quantity_;

    if (side_ == MarketSide::Buy)
        return std::max(1, ctx.trade->maxBuyQuantity(ctx, goodsId_));
    const auto* item = ctx.player->inventory().find(goodsId_);
    return item ? item->qty : 1;
}

ActionResult MarketTradeCommand::execute(GameContext& ctx) const {
    const int quantity = requestedQuantity(ctx);
    const int hourBefore = ctx.time->hour();
    const auto trade = side_ == MarketSide::Buy
        ? ctx.trade->buy(ctx, goodsId_, quantity)
        : ctx.trade->sell(ctx, goodsId_, quantity);

    if (!trade.ok) return ActionResult::rejected(trade.msg);
    if (ctx.time->hour() == hourBefore) return ActionResult::instant(trade.msg);
    return ActionResult::timed(trade.msg);
}

ActionResult StudyCommand::execute(GameContext& ctx) const {
    const BalanceDef& b = ctx.config.balance();
    if (ctx.locationId != "library") return ActionResult::rejected("学习要去图书馆");
    if (!ctx.player->energy().spend(b.studyStamina))
        return ActionResult::rejected("体力不支，看不进书……（学习需要 " +
                                  std::to_string(b.studyStamina) + " 点体力，回宿舍睡一觉）");
    std::string msg;
    int gain = ctx.player->study().study(mode_, ctx.player->energy(),
                                         ctx.time->week(), msg);
    if (ctx.rng.chance(0.10)) {
        ctx.player->addStudy(2);
        msg += "，进入心流状态！";
        gain += 2;
    }
    ctx.time->spendHours(b.studyHours, "学习");
    ctx.time->markStudied();
    return ActionResult::timed(msg + "，平时分 +" + std::to_string(gain) +
                            "（当前 " + std::to_string(ctx.player->studyScore()) + "）");
}

ActionResult SleepCommand::execute(GameContext& ctx) const {
    const BalanceDef& b = ctx.config.balance();
    if (ctx.locationId != "dorm")
        return ActionResult::rejected("只能回宿舍睡觉（在外面熬到凌晨 2 点会昏迷进校医院）");

    const int nextMorning = 24 + TimeSystem::kWakeHour;
    int duration = nextMorning - ctx.time->hour();
    std::string extra;
    if (ctx.rng.chance(b.insomniaChance)) {
        duration = std::max(1, duration - b.insomniaPenaltyHours);
        extra = "｜失眠了……辗转反侧，少睡了 " +
                std::to_string(b.insomniaPenaltyHours) + " 个小时";
    }

    const std::string bedClock = ctx.time->clockText();
    auto& energy = ctx.player->energy();
    const int before = energy.get();
    if (duration >= b.sleepFullHours) {
        energy.restoreFull();
    } else {
        energy.add(duration * energy.max() / b.sleepFullHours);
    }
    const int recovered = energy.get() - before;

    const bool weekRolled = ctx.time->advanceDay();
    std::string msg = "你在 " + bedClock + " 睡下，一觉到早上 8:00（体力 +" +
                      std::to_string(recovered) + "）" + extra;
    if (weekRolled) msg += "｜本周结束，周日结算见。";
    return ActionResult::timed(msg);
}

ActionResult LearnStockCommand::execute(GameContext& ctx) const {
    const BalanceDef& b = ctx.config.balance();
    if (!ctx.player->energy().spend(b.learnStockStaminaCost))
        return ActionResult::rejected("精力不支，看不进书……（学股市知识需要 " +
                                  std::to_string(b.learnStockStaminaCost) +
                                  " 点体力，回宿舍休息恢复）");
    int gain = ctx.rng.range(b.learnStockGainMin, b.learnStockGainMax);
    int before = ctx.player->stockSkill();
    ctx.player->addStockSkill(gain);
    int after = ctx.player->stockSkill();
    ctx.time->spendHours(b.learnStockHours, "学股市");
    std::string msg = "啃了 " + std::to_string(b.learnStockHours) +
                      " 个小时 K 线教材（体力 -" + std::to_string(b.learnStockStaminaCost) +
                      "），股力 +" + std::to_string(after - before) +
                      "（" + std::to_string(before) + "→" + std::to_string(after) + "）";
    if (before < b.stockSkillMax && after >= b.stockSkillMax)
        msg += "｜你对庄家的套路已了如指掌！";
    return ActionResult::timed(msg);
}

ActionResult CaffeineCommand::execute(GameContext& ctx) const {
    const BalanceDef& b = ctx.config.balance();
    const GoodsDef* g = ctx.config.goods("coffee_ticket");
    if (!g) return ActionResult::rejected("（咖啡券商品未定义）");
    const Inventory::Item* item = ctx.player->inventory().find("coffee_ticket");
    if (!item) return ActionResult::rejected("背包里没有「" + g->name + "」……学长处可购入。");
    if (ctx.player->energy().get() >= ctx.player->energy().max())
        return ActionResult::rejected("精神得很，喝咖啡纯属浪费。");
    ctx.player->inventory().remove("coffee_ticket", 1);
    int before = ctx.player->energy().get();
    ctx.player->energy().add(b.caffeineStamina);
    int after = ctx.player->energy().get();
    return ActionResult::instant("灌下一杯咖啡（-1「" + g->name + "」），体力 +" +
                            std::to_string(after - before) + "（" +
                            std::to_string(before) + "→" + std::to_string(after) +
                            "），继续盯盘！");
}

namespace {
bool canMeet(const GameContext& ctx, const std::string& npcId) {
    const auto* place = ctx.config.location(ctx.locationId);
    return place && !npcId.empty() && place->npcId == npcId;
}

int chatChange(int delta, bool tired, bool birthday) {
    if (tired && (delta > 1 || delta < -1)) delta /= 2;
    if (birthday) delta *= 2;
    return delta;
}
}

ActionResult SocialPickCommand::execute(GameContext& ctx) const {
    const BalanceDef& b = ctx.config.balance();
    if (!canMeet(ctx, npcId_))
        return ActionResult::rejected("你们没碰上，换个地方找找吧。");
    const NpcDef* n = ctx.config.npc(npcId_);
    if (!n) return ActionResult::rejected("（无效的 NPC）");
    if (!ctx.player->energy().spend(b.socialStamina))
        return ActionResult::rejected("你累得说不出话了。先歇会儿吧，聊天需要 " +
                                  std::to_string(b.socialStamina) + " 点体力。");
    ctx.time->spendHours(b.socialHours, "社交");
    const bool tired = ctx.npcs->socializedToday(npcId_, ctx.time->week(), ctx.time->day());
    const bool birthday = ctx.time->week() == NpcSystem::birthWeek(npcId_);
    const int delta = chatChange(delta_, tired, birthday);
    ctx.npcs->markSocial(npcId_, ctx.time->week(), ctx.time->day());
    int before = ctx.npcs->affinity(npcId_);
    ctx.npcs->addAffinity(npcId_, delta);
    std::string msg = reply_.empty() ? "和" + n->name + "一起：" + text_ :
                      n->name + "  「" + reply_ + "」";
    msg += "\n" + ctx.npcs->affinityReport(npcId_, before);
    if (tired && before != ctx.npcs->affinity(npcId_)) msg += "  今天已互动，变化减半。";
    if (birthday && before != ctx.npcs->affinity(npcId_)) msg += "  这周过生日，变化翻倍。";
    return ActionResult::timed(msg, npcId_);
}

ActionResult GiftCommand::execute(GameContext& ctx) const {
    if (!canMeet(ctx, npcId_))
        return ActionResult::rejected("你们没碰上，换个地方找找吧。");
    const NpcDef* n = ctx.config.npc(npcId_);
    const SocialPoolDef* pool = ctx.config.socialPool(npcId_);
    if (!n || !pool || pool->giftGoods.empty())
        return ActionResult::rejected("（这位 NPC 没有专属赠礼设定）");
    const GoodsDef* g = ctx.config.goods(pool->giftGoods);
    if (!g) return ActionResult::rejected("（赠礼商品无效）");
    const Inventory::Item* item = ctx.player->inventory().find(pool->giftGoods);
    if (!item) return ActionResult::rejected("背包里没有「" + g->name + "」，下回再带来吧。");

    if (!ctx.player->energy().spend(3))
        return ActionResult::rejected("先歇一歇吧，送礼需要 3 点体力。");
    ctx.time->spendHours(1, "送礼");
    ctx.player->inventory().remove(pool->giftGoods, 1);
    int before = ctx.npcs->affinity(npcId_);
    ctx.npcs->addAffinity(npcId_, pool->giftAffinity);
    ctx.npcs->markSocial(npcId_, ctx.time->week(), ctx.time->day());
    std::string msg = pool->giftReply.empty() ? n->name + "收下了礼物。" :
                      n->name + "  「" + pool->giftReply + "」";
    msg += "\n送出「" + g->name + "」×1  " + ctx.npcs->affinityReport(npcId_, before);
    return ActionResult::timed(msg, npcId_);
}
