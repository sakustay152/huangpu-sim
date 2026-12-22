// 功能导读  创建时既保留文字又保留待处理信息。下周计算市场趋势时读结构化字段，之后清空旧消息。
// 配套文件  src/economy/NewsSystem.cpp
//
// B08  铁  把同学的消息接到市场变化上
// 情报记录涉及的商品、时间和方向。生成消息、保存待生效内容、应用与失效各有不同入口。
// 自测  读取一条尚未生效的消息，检查保存后能否恢复。
#pragma once

#include <optional>
#include <string>
#include <vector>
#include "economy/Rumor.h"
#include "util/Json.h"

class ConfigManager;
class Random;

// 情报是对下一周行情的概率性提示，不直接修改商品价格或玩家资金。
class NewsSystem {
public:
    NewsSystem(const ConfigManager& config, Random& random);

    Rumor rollRumor(int currentWeek, const std::string& source = "室友");
    // 这个函数负责判断传闻是否要影响原来的走向。
    double influenceTrend(const std::string& goodsId, double currentTrend, double amplitude, int targetWeek);
    void appendFriendTip();
    void consumePending();

    bool hasPending() const noexcept { return pending_.has_value(); }
    const std::optional<Rumor>& pending() const noexcept { return pending_; }
    const std::vector<std::string>& texts() const noexcept { return texts_; }

    Json toJson() const;
    void fromJson(const Json& value);
    void restoreLegacy(const Json& pendingRumor, const Json& rumorTexts, int currentWeek = 1);

private:
    const ConfigManager& config_;
    Random& random_;
    std::optional<Rumor> pending_;
    std::vector<std::string> texts_;
};
