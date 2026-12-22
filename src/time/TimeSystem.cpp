// 功能导读  spendHours 记录用时和类别，advanceDay 专门推进日期。翻周时先留住上一周的学习状态，供结算使用。
// 跨文件追踪  F11。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/time/TimeSystem.h
//
// C04  玺  让多种输入调用相同行动
// 解析时识别商品、方向和数量，执行时读取最新状态。时间对象负责记录消耗和日期变化，界面负责收集请求。
// 自测  比较指定数量、买满和数量为零的订单，找到各自停止的位置。
#include "time/TimeSystem.h"

#include "core/ConfigManager.h"
#include "util/JsonUtil.h"

#include <cstdio>

TimeSystem::TimeSystem(const ConfigManager& cfg)
    : weeks_(cfg.balance().weeks) {}

const char* TimeSystem::dayName() const {
    static const char* names[] = {"周一", "周二", "周三", "周四", "周五", "周六", "周日"};
    int d = day_;
    if (d < 0) d = 0;
    if (d > 6) d = 6;
    return names[d];
}

std::string TimeSystem::clockText() const {
    char buf[32];
    if (hour_ < 24) {
        std::snprintf(buf, sizeof(buf), "%02d:00", hour_);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "次日 %02d:00", hour_ - 24);
    return buf;
}

bool TimeSystem::advanceDay() {
    bool weekRolled = false;
    // F11.04  先保存本周学习状态，再推进星期。星期用 0 到 6 表示，超过 6 归零并把周数加一。
    lastWeekStudied_ = studiedThisWeek_;
    // 换日时先把星期的数字加 1。
    ++day_;
    if (day_ > 6) {
        day_ = 0;
        ++week_;
        studiedThisWeek_ = false;
        weekRolled = true;
    }
    // 再把时钟拨回起床时间。
    hour_ = kWakeHour;
    return weekRolled;
}

Json TimeSystem::toJson() const {
    Json wh = Json::object();
    for (const auto& [tag, h] : weeklyHours_) wh[tag] = h;
    return Json{
        {"week", week_},
        {"day", day_},
        {"hour", hour_},
        {"weather", weather_},
        {"studiedThisWeek", studiedThisWeek_},
        {"lastWeekStudied", lastWeekStudied_},
        {"weeklyHours", wh},
    };
}

void TimeSystem::fromJson(const Json& j) {
    week_ = ju::getOr(j, "week", week_);
    day_ = ju::getOr(j, "day", day_);
    hour_ = ju::getOr(j, "hour", hour_);
    weather_ = ju::getOr(j, "weather", 0);
    studiedThisWeek_ = ju::getOr(j, "studiedThisWeek", studiedThisWeek_);
    lastWeekStudied_ = ju::getOr(j, "lastWeekStudied", lastWeekStudied_);
    if (hour_ < kWakeHour) hour_ = kWakeHour;
    if (hour_ > kCurfewHour) hour_ = kCurfewHour;
    weeklyHours_.clear();
    if (j.contains("weeklyHours") && j["weeklyHours"].is_object())
        for (auto it = j["weeklyHours"].begin(); it != j["weeklyHours"].end(); ++it)
            weeklyHours_[it.key()] = it.value().get<int>();
}
