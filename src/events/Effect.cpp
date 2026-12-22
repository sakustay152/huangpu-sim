// 功能导读  从 EffectFactory 找具体类型。普通效果当场写入，延迟效果登记到调度器，带条件的效果还要先判断能否执行。
// 跨文件追踪  F15。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/events/Effect.h
//
// D04  昀  让一个选项触发多种改变
// 多个效果实现同一种执行接口。回答后按配置依次应用，体力等有上限的值根据实际变化反馈。
// 自测  比较好感效果、写入标记和延迟效果何时生效。
#include "events/Effect.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "economy/Market.h"
#include "events/Condition.h"
#include "events/EventScheduler.h"
#include "player/Inventory.h"
#include "player/Player.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"
#include "util/JsonUtil.h"

std::string MoneyEffect::apply(GameContext& ctx) const {
    const ConfigManager& cfg = ctx.config;
    // 金额大于或等于 0，就进入增加现金的分支。
    if (amount_ >= 0) {
        // 找到玩家的钱包，调用 add 把这笔钱加进去。
        ctx.player->wallet().add(amount_);
        // 再生成说明文字。显示说明时不会再加一次钱。
        return "现金 +" + std::to_string(amount_);
    }
    int want = -amount_;
    int take = std::min(ctx.player->wallet().get(), want);
    if (take > 0) ctx.player->wallet().spend(take);
    return take >= want ? "现金 -" + std::to_string(want)
                        : "现金 -" + std::to_string(take) + "（现金不足，掏空了钱包）";
}

std::string RandomMoneyEffect::apply(GameContext& ctx) const {
    int amount = ctx.rng.range(std::min(min_, max_), std::max(min_, max_));
    if (amount > 0) ctx.player->wallet().add(amount);
    return "现金 +" + std::to_string(amount);
}

std::string AffinityEffect::apply(GameContext& ctx) const {
    const NpcDef* n = ctx.config.npc(npcId_);
    if (!n) return "（无效的 NPC: " + npcId_ + "）";
    int before = ctx.npcs->affinity(npcId_);
    ctx.npcs->addAffinity(npcId_, delta_);
    return n->name + " " + ctx.npcs->affinityReport(npcId_, before);
}

std::string FlagEffect::apply(GameContext& ctx) const {
    ctx.flags->set(flag_);
    if (flag_ == "goal_set") return "账本扉页上写下了这学期的目标。";
    if (flag_ == "club_member") return "罗露西在文创社花名册上添了你的名字。";
    if (flag_ == "bro_talk") return "阿灿把手机翻了个面。这一回，他没急着回群消息。";
    if (flag_ == "senior_notes")
        return "陈默把你介绍给了复印店。考研资料进货价降低 " +
            std::to_string(std::lround((1.0 - ctx.config.balance().kaoyanDiscount)*100)) + "%。";
    if (flag_ == "inner_ticket")
        return "罗露西把你加进了联络群。演出门票卖价提高 " +
            std::to_string(std::lround((ctx.config.balance().innerTicketBonus-1.0)*100)) + "%。";
    return "获得剧情标记：" + flag_;
}

std::string PriceShockEffect::apply(GameContext& ctx) const {
    const GoodsDef* g = ctx.config.goods(goodsId_);
    if (!g) return "（无效的商品: " + goodsId_ + "）";
    ctx.market->applyShock(goodsId_, mult_, days_);
    return "「" + g->name + "」价格" + (mult_ >= 1.0 ? "暴涨" : "暴跌") + "（x" +
           std::to_string(mult_).substr(0, 4) + "，持续 " + std::to_string(days_) + " 天）";
}

std::string ItemEffect::apply(GameContext& ctx) const {
    const GoodsDef* g = ctx.config.goods(goodsId_);
    if (!g) return "（无效的商品: " + goodsId_ + "）";
    int fit = ctx.player->inventory().freeSlots() / g->slots;
    int realQty = std::min(qty_, fit);
    if (realQty <= 0) return "「" + g->name + "」x" + std::to_string(qty_) + " 放不下，只好放弃";
    ctx.player->inventory().add(goodsId_, realQty, 0.0, g->slots);
    std::string msg = "获得「" + g->name + "」x" + std::to_string(realQty);
    if (realQty < qty_) msg += "（背包满了，只装下一部分）";
    return msg;
}

int ItemEffect::estimateMoneyDelta() const {
    return 0; // 保守估计：免费物品不算现金收益
}

std::string StudyEffect::apply(GameContext& ctx) const {
    ctx.player->addStudy(delta_);
    if (delta_ > 0) ctx.time->markStudied();
    std::string sign = delta_ >= 0 ? "+" : "";
    return "平时分 " + sign + std::to_string(delta_) +
           "（当前 " + std::to_string(ctx.player->studyScore()) + "）";
}

std::string StaminaEffect::apply(GameContext& ctx) const {
    auto& energy = ctx.player->energy();
    // 先抄下当前体力。比如现在是 98。
    const int before = energy.get();
    if (delta_ >= 0) energy.add(delta_);
    else energy.spend(delta_ < -before ? before : -delta_);
    // 快满时只显示实际恢复的点数，体力不足时最多扣到零。
    // 用改变后的体力减去原数。就算配置写加 8，最多到 100，所以这次只显示加 2。
    const int change = energy.get() - before;
    return std::string("体力 ") + (change > 0 ? "+" : "") + std::to_string(change) +
           "（当前 " + std::to_string(energy.get()) + "）";
}

// F15.04  延迟效果先登记到期周和效果资料。当前选项已经生效，具体奖励还要等到结算。
std::string ScheduledEffect::apply(GameContext& ctx) const {
    int due = ctx.time->week() + weeks_;
    ctx.events->scheduleEffect(due, effectJson_);
    return "（这件事将在第 " + std::to_string(due) + " 周有结果）";
}

IfEffect::IfEffect(std::unique_ptr<ICondition> cond, std::vector<std::unique_ptr<IEffect>> effects)
    : cond_(std::move(cond)), effects_(std::move(effects)) {}

IfEffect::~IfEffect() = default;

std::string IfEffect::apply(GameContext& ctx) const {
    if (cond_ && !cond_->test(ctx)) return "";
    std::string out;
    for (const auto& e : effects_) {
        std::string m = e->apply(ctx);
        if (!m.empty()) out += (out.empty() ? "" : "；") + m;
    }
    return out;
}

int IfEffect::estimateMoneyDelta() const {
    int sum = 0;
    for (const auto& e : effects_) sum += e->estimateMoneyDelta();
    return sum;
}

std::unique_ptr<IEffect> EffectFactory::create(const Json& j) {
    std::string type = ju::getOr<std::string>(j, "type", "");
    if (type == "money")
        return std::make_unique<MoneyEffect>(ju::getOr(j, "amount", 0));
    if (type == "randomMoney")
        return std::make_unique<RandomMoneyEffect>(ju::getOr(j, "min", 0), ju::getOr(j, "max", 0));
    if (type == "affinity")
        return std::make_unique<AffinityEffect>(ju::getOr<std::string>(j, "npc", ""),
                                                ju::getOr(j, "delta", 0));
    if (type == "flag")
        return std::make_unique<FlagEffect>(ju::getOr<std::string>(j, "flag", ""));
    if (type == "priceShock")
        return std::make_unique<PriceShockEffect>(ju::getOr<std::string>(j, "goods", ""),
                                                  ju::getOr(j, "mult", 1.0),
                                                  ju::getOr(j, "days", 1));
    if (type == "item")
        return std::make_unique<ItemEffect>(ju::getOr<std::string>(j, "goods", ""),
                                            ju::getOr(j, "qty", 1));
    if (type == "study")
        return std::make_unique<StudyEffect>(ju::getOr(j, "delta", 0));
    if (type == "stamina")
        return std::make_unique<StaminaEffect>(ju::getOr(j, "delta", 0));
    if (type == "scheduled")
        return std::make_unique<ScheduledEffect>(ju::getOr(j, "weeks", 1), j.value("effect", Json::object()));
    if (type == "if") {
        auto cond = ConditionFactory::create(j.value("cond", Json::object()));
        std::vector<std::unique_ptr<IEffect>> effects;
        if (j.contains("effects") && j["effects"].is_array())
            for (const auto& e : j["effects"]) effects.push_back(EffectFactory::create(e));
        return std::make_unique<IfEffect>(std::move(cond), std::move(effects));
    }
    throw std::runtime_error("未知效果类型: \"" + type + "\"（events.json 校验）");
}
