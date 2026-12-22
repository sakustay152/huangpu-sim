// C04  玺  让多种输入调用相同行动
// 解析时识别商品、方向和数量，执行时读取最新状态。时间对象负责记录消耗和日期变化，界面负责收集请求。
// 自测  比较指定数量、买满和数量为零的订单，找到各自停止的位置。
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
    // R8：打工小费 —— 15% 概率客人多给 ¥20-50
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
    // 试着输入 b 2 max。把中间的 2 读成商品序号。
    const auto index = strutil::parseInt(tokens[1]);
    const auto& goods = ctx.config.goods();
    // 先检查序号。商品只有 5 种时，填 6 就要停下。
    if (!index || *index < 1 || *index > static_cast<int>(goods.size()) || !ctx.config.location(ctx.locationId)) {
        error = "请输入有效商品序号";
        return nullptr;
    }

    // b 2 默认买 1 件，b 2 max 留到执行时再查上限。
    std::optional<int> quantity = 1;
    if (tokens.size() == 3) {
        // max 表示尽量多买。reset 清空刚才的 1，留到执行时再计算数量。
        if (tokens[2] == "max") quantity.reset();
        else {
            quantity = strutil::parseInt(tokens[2]);
            // 如果明确写了 0 件，就会收到提示。0 和 max 是两种意思。
            if (!quantity || *quantity <= 0) {
                error = "数量须为正整数或 max";
                return nullptr;
            }
        }
    }
    const auto side = tokens[0] == "b" ? MarketSide::Buy : MarketSide::Sell;
    // 商品表保留所有商品并按配置排序。屏幕的第 2 项，对应数组中的下标 1。
    return std::make_unique<MarketTradeCommand>(side, goods[*index - 1].id, quantity);
}

int MarketTradeCommand::requestedQuantity(const GameContext& ctx) const {
    if (quantity_) return *quantity_; // 明确输入的数量不作修改，0 仍会被拒绝。

    // 只有选择“买满”或“卖完”才走到这里。没有可成交数量时，让交易层按 1 件给出原因。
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
    // R7：心流时刻 —— 10% 概率沉浸学习额外 +2 分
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

    // 睡眠时长：从当前时刻睡到次日 8:00
    const int nextMorning = 24 + TimeSystem::kWakeHour;  // 以今天零点为起点，明早八点就是第 32 小时。
    int duration = nextMorning - ctx.time->hour();
    std::string extra;
    if (ctx.rng.chance(b.insomniaChance)) {
        duration = std::max(1, duration - b.insomniaPenaltyHours);
        extra = "｜失眠了……辗转反侧，少睡了 " +
                std::to_string(b.insomniaPenaltyHours) + " 个小时";
    }

    const std::string bedClock = ctx.time->clockText(); // 睡前时刻（advanceDay 前取）
    auto& energy = ctx.player->energy();
    const int before = energy.get();
    if (duration >= b.sleepFullHours) {
        energy.restoreFull();
    } else {
        energy.add(duration * energy.max() / b.sleepFullHours);
    }
    // 睡前已有 98 点体力且上限为 100，恢复提示只显示真正增加的 2 点。
    const int recovered = energy.get() - before;

    const bool weekRolled = ctx.time->advanceDay(); // 推进到次日 8:00（周日→周一触发周结算）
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

// C05  玺  让聊天和送礼承担各自的成本
// 聊天先核对地点、时间与体力，再按当天互动和生日调整好感。送礼还要求背包中确有对应物品。
// 自测  只有两点体力时送礼，检查咖啡券仍在且时钟不变。
namespace {
bool canMeet(const GameContext& ctx, const std::string& npcId) {
    const auto* place = ctx.config.location(ctx.locationId);
    return place && !npcId.empty() && place->npcId == npcId;
}

// 先减半再翻倍。C++ 整数除法会舍去小数，所以 +1、-1 要保留原来的方向。
int chatChange(int delta, bool tired, bool birthday) {
    // 这天第二次聊天，原本加 5。整数 5 除以 2 得 2。原本只加 1 就保留 1，减 1 也保留。
    if (tired && (delta > 1 || delta < -1)) delta /= 2;
    // 如果又碰上生日周，刚才算出的 2 再乘 2，得到 4。
    if (birthday) delta *= 2;
    return delta;
}
} // namespace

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
    // 同一天的第二次聊天先减半，遇到生日周再翻倍。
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
    // 先找人。打开菜单后即使换了地点，这里也会重新确认能否见面。
    if (!canMeet(ctx, npcId_))
        return ActionResult::rejected("你们没碰上，换个地方找找吧。");
    const NpcDef* n = ctx.config.npc(npcId_);
    const SocialPoolDef* pool = ctx.config.socialPool(npcId_);
    if (!n || !pool || pool->giftGoods.empty())
        return ActionResult::rejected("（这位 NPC 没有专属赠礼设定）");
    const GoodsDef* g = ctx.config.goods(pool->giftGoods);
    if (!g) return ActionResult::rejected("（赠礼商品无效）");
    // 例如在图书馆见到陈默，查看背包中的咖啡券。
    const Inventory::Item* item = ctx.player->inventory().find(pool->giftGoods);
    // 没找到就停下来。到这里为止，体力、时间和好感都没有变。
    if (!item) return ActionResult::rejected("背包里没有「" + g->name + "」，下回再带来吧。");

    // 有礼物才尝试花 3 点体力。体力不够也会停下。
    if (!ctx.player->energy().spend(3))
        return ActionResult::rejected("先歇一歇吧，送礼需要 3 点体力。");
    // 检查通过后，送礼花掉 1 小时。
    ctx.time->spendHours(1, "送礼");
    // 从背包里拿走 1 份礼物。
    ctx.player->inventory().remove(pool->giftGoods, 1);
    int before = ctx.npcs->affinity(npcId_);
    // 按礼物配置增加好感，实际结果还要看 100 点上限。
    ctx.npcs->addAffinity(npcId_, pool->giftAffinity);
    ctx.npcs->markSocial(npcId_, ctx.time->week(), ctx.time->day());
    std::string msg = pool->giftReply.empty() ? n->name + "收下了礼物。" :
                      n->name + "  「" + pool->giftReply + "」";
    msg += "\n送出「" + g->name + "」×1  " + ctx.npcs->affinityReport(npcId_, before);
    // 把人物编号交给会话。陈默的编号是 senior，调度器会据此查他的故事。
    return ActionResult::timed(msg, npcId_);
}
