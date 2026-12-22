// 功能导读  玩家把钱包、背包和学习状态组合在一起。成交回调写入流水，余额与物品的变动由交易流程先完成。
// 跨文件追踪  F18。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/player/Player.h
//
// C03  玺  把玩家状态组合成一体
// 玩家集中持有钱包、体力、背包等对象。目标和收入统计从实际交易与学期进度获取信息，供结算和显示使用。
// 自测  区分现金、持有物品和累计收入，解释卖出后哪几项改变。
#include "player/Player.h"

#include <algorithm>
#include <cstdio>

#include "core/ConfigManager.h"
#include "util/JsonUtil.h"

Player::Player(const ConfigManager& cfg)
    : inventory_(cfg.balance().maxSlots),
      energy_(cfg),
      study_(cfg),
      stockSkill_(cfg.balance().stockSkillStart),
      stockSkillMax_(cfg.balance().stockSkillMax) {}

void Player::onTradeCompleted(const TradeCompletedEvent& e) {
    const GoodsDef* g = nullptr; // 文本由调用方补充商品名太绕，这里只记 id/qty/金额
    (void)g;
    char buf[128];
    // F18.03  收到成交消息后，将方向、编号、数量和金额组合成一条记录。这里写流水，不会再次扣款。
    std::snprintf(buf, sizeof(buf), "%s %s x%d 金额 %d",
                  e.isBuy ? "买入" : "卖出", e.goodsId.c_str(), e.qty, e.total);
    // 在流水列表末尾加入文字。这里只记一笔事情。
    ledger_.push_back(buf);
    // 流水超过 200 条，就去掉最老的一条。
    // F18.04  记录超过 200 条时移除最早的一条。历史文字有上限，真实余额由钱包单独保存。
    if (ledger_.size() > 200) ledger_.erase(ledger_.begin()); // 流水上限，防膨胀
}

Json Player::toJson() const {
    return Json{
        {"wallet", wallet_.toJson()},
        {"inventory", inventory_.toJson()},
        {"studyScore", study_.score()},   // 旧版本仍能读
        {"study", study_.toJson()},       // 新字段：failed
        {"stamina", energy_.toJson()},
        {"stockSkill", stockSkill_},
        {"ledger", ledger_},
        {"incWork", incWork_}, {"incTip", incTip_},
        {"incMarketBuy", incMarketBuy_}, {"incMarketSell", incMarketSell_},
        {"incStock", incStock_}, {"incDiv", incDiv_},
    };
}

void Player::fromJson(const Json& j) {
    if (j.contains("wallet")) wallet_.fromJson(j["wallet"]);
    if (j.contains("inventory")) inventory_.fromJson(j["inventory"]);
    if (j.contains("study")) study_.fromJson(j["study"]);
    else study_.setScore(ju::getOr(j, "studyScore", study_.score()));  // 旧档
    stockSkill_ = ju::getOr(j, "stockSkill", stockSkill_);
    if (stockSkill_ < 0) stockSkill_ = 0;
    if (stockSkill_ > stockSkillMax_) stockSkill_ = stockSkillMax_;
    if (j.contains("stamina")) energy_.fromJson(j["stamina"]);
    ledger_.clear();
    if (j.contains("ledger") && j["ledger"].is_array())
        for (const auto& e : j["ledger"]) ledger_.push_back(e.get<std::string>());
    if (ledger_.size() > 200) ledger_.erase(ledger_.begin(), ledger_.begin() + static_cast<long>(ledger_.size() - 200));
    incWork_ = ju::getOr(j, "incWork", incWork_);
    incTip_ = ju::getOr(j, "incTip", incTip_);
    incMarketBuy_ = ju::getOr(j, "incMarketBuy", incMarketBuy_);
    incMarketSell_ = ju::getOr(j, "incMarketSell", incMarketSell_);
    incStock_ = ju::getOr(j, "incStock", incStock_);
    incDiv_ = ju::getOr(j, "incDiv", incDiv_);
}
