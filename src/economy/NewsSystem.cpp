// 功能导读  创建时既保留文字又保留待处理信息。下周计算市场趋势时读结构化字段，之后清空旧消息。
// 跨文件追踪  F13。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/economy/NewsSystem.h
//
// B08  铁  把同学的消息接到市场变化上
// 情报记录涉及的商品、时间和方向。生成消息、保存待生效内容、应用与失效各有不同入口。
// 自测  读取一条尚未生效的消息，检查保存后能否恢复。
#include "economy/NewsSystem.h"

#include <algorithm>
#include <cmath>
#include "core/ConfigManager.h"
#include "core/Random.h"
#include "util/JsonUtil.h"

std::string Rumor::text() const {
    if (!valid()) return {};
    const std::string displayName = goodsName.empty() ? goodsId : goodsName;
    const double safeAccuracy = std::isfinite(accuracy) ? std::clamp(accuracy, 0.0, 1.0) : 0.8;
    return "【" + source + "情报】听说下周「" + displayName + "」的价格可能要" +
           (expectedUp ? "涨" : "跌") + "，准确率约 " +
           std::to_string(static_cast<int>(safeAccuracy * 100.0 + 0.5)) + "%";
}

Json Rumor::toJson() const {
    return Json{{"goodsId", goodsId}, {"goodsName", goodsName}, {"source", source},
                {"expectedUp", expectedUp}, {"accuracy", accuracy},
                {"createdWeek", createdWeek}, {"expiresWeek", expiresWeek}};
}

Rumor Rumor::fromJson(const Json& value) {
    Rumor rumor;
    rumor.goodsId = ju::getOr<std::string>(value, "goodsId", ju::getOr<std::string>(value, "goods", ""));
    rumor.goodsName = ju::getOr<std::string>(value, "goodsName", "");
    rumor.source = ju::getOr<std::string>(value, "source", "室友");
    rumor.expectedUp = ju::getOr<bool>(value, "expectedUp", ju::getOr<bool>(value, "up", true));
    rumor.accuracy = ju::getOr<double>(value, "accuracy", 0.8);
    rumor.createdWeek = ju::getOr<int>(value, "createdWeek", 1);
    rumor.expiresWeek = ju::getOr<int>(value, "expiresWeek", rumor.createdWeek + 1);
    rumor.accuracy = std::isfinite(rumor.accuracy) ? std::clamp(rumor.accuracy, 0.0, 1.0) : 0.8;
    rumor.createdWeek = std::max(1, rumor.createdWeek);
    rumor.expiresWeek = std::max(rumor.createdWeek, rumor.expiresWeek);
    return rumor;
}

NewsSystem::NewsSystem(const ConfigManager& config, Random& random)
    : config_(config), random_(random) {}

Rumor NewsSystem::rollRumor(int currentWeek, const std::string& source) {
    const auto& goods = config_.goods();
    if (goods.empty()) {
        pending_.reset();
        texts_.clear();
        return Rumor{};
    }
    // F13.01  从商品表选一个下标。前面先排除了空表，否则对零取余会出错。
    const std::size_t index = static_cast<std::size_t>(random_.next() % goods.size());
    const GoodsDef& selected = goods[index];

    Rumor rumor;
    rumor.goodsId = selected.id;
    rumor.goodsName = selected.name;
    rumor.source = source.empty() ? "匿名" : source;
    rumor.expectedUp = random_.chance(0.5);
    const double accuracy = config_.balance().rumorAccuracy;
    rumor.accuracy = std::isfinite(accuracy) ? std::clamp(accuracy, 0.0, 1.0) : 0.8;
    // F13.02  保存创建周与失效周。还要保留商品编号、预期方向和可信度，才能在下一周参与计算。
    rumor.createdWeek = std::max(1, currentWeek);
    rumor.expiresWeek = rumor.createdWeek + 1;

    // F13.03  pending_ 保留下一周要用的结构化记录，texts_ 留给界面显示。两者用途不同。
    pending_ = rumor;
    texts_.clear();
    texts_.push_back(rumor.text());
    return rumor;
}

double NewsSystem::influenceTrend(const std::string& goodsId, double currentTrend,
                                  double amplitude, int targetWeek) {
    // 如果根本没有消息，或者说的是另一件商品，就保留原来的结果。
    // F13.05  早退条件挡住没有待处理消息、商品不符、过早或过期的情况，原趋势直接返回。
    if (!pending_ || pending_->goodsId != goodsId || targetWeek <= pending_->createdWeek ||
        // 已经过期也保持原样。
        targetWeek > pending_->expiresWeek) return currentTrend;
    const double safeAmplitude = std::max(0.0, amplitude);
    if (!std::isfinite(safeAmplitude) || safeAmplitude <= 0.0) return currentTrend;
    // 情报不是保证命中：按准确率决定是否让趋势朝提示方向偏移。
    // 条件满足时还要进行一次随机判断。
    // F13.06  只有本次随机检查通过才应用消息方向，否则沿用原值。消息文本本身不会直接改价格。
    if (random_.chance(pending_->accuracy)) {
        const double magnitude = random_.uniform(safeAmplitude * 0.4, safeAmplitude);
        return pending_->expectedUp ? magnitude : -magnitude;
    }
    return currentTrend;
}

void NewsSystem::appendFriendTip() {
    const auto& goods = config_.goods();
    if (goods.empty()) return;
    const GoodsDef& selected = goods[random_.next() % goods.size()];
    const bool up = random_.chance(0.5);
    texts_.push_back("【好友密报】听说下周「" + selected.name + "」可能要" +
                     (up ? "涨" : "跌") + "，可别外传。");
}

void NewsSystem::consumePending() {
    pending_.reset();
}

Json NewsSystem::toJson() const {
    Json texts = Json::array();
    for (const auto& line : texts_) texts.push_back(line);
    return Json{{"pending", pending_ ? pending_->toJson() : Json(nullptr)}, {"texts", texts}};
}

void NewsSystem::fromJson(const Json& value) {
    pending_.reset();
    texts_.clear();
    if (!value.is_object()) return;
    const auto pendingIt = value.find("pending");
    if (pendingIt != value.end() && pendingIt->is_object()) {
        Rumor rumor = Rumor::fromJson(*pendingIt);
        if (rumor.valid() && config_.goods(rumor.goodsId)) {
            const GoodsDef* definition = config_.goods(rumor.goodsId);
            rumor.goodsName = definition->name;
            pending_ = rumor;
        }
    }
    const auto textsIt = value.find("texts");
    if (textsIt != value.end() && textsIt->is_array()) {
        for (const auto& item : *textsIt) {
            if (item.is_string()) texts_.push_back(item.get<std::string>());
        }
    }
    if (texts_.empty() && pending_) texts_.push_back(pending_->text());
}

void NewsSystem::restoreLegacy(const Json& pendingRumor, const Json& rumorTexts, int currentWeek) {
    pending_.reset();
    texts_.clear();
    if (pendingRumor.is_object()) {
        Rumor rumor = Rumor::fromJson(pendingRumor);
        if (rumor.valid()) {
            const std::string id = rumor.goodsId;
            if (const GoodsDef* definition = config_.goods(id)) {
                rumor.goodsName = definition->name;
                const double accuracy = config_.balance().rumorAccuracy;
                rumor.accuracy = std::isfinite(accuracy) ? std::clamp(accuracy, 0.0, 1.0) : 0.8;
                if (!pendingRumor.contains("createdWeek")) {
                    rumor.createdWeek = std::max(1, currentWeek);
                    rumor.expiresWeek = rumor.createdWeek + 1;
                }
                pending_ = rumor;
            }
        }
    }
    if (rumorTexts.is_array()) {
        for (const auto& item : rumorTexts) {
            if (item.is_string()) texts_.push_back(item.get<std::string>());
        }
    }
    if (texts_.empty() && pending_) texts_.push_back(pending_->text());
}
