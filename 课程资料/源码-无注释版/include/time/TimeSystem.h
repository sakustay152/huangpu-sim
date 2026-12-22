#pragma once
#include "core/ISaveable.h"
#include "util/Json.h"
#include <map>
#include <string>

class ConfigManager;

class TimeSystem : public ISaveable {
public:
    explicit TimeSystem(const ConfigManager& cfg);

    static constexpr int kCurfewHour = 26;
    static constexpr int kWakeHour = 8;

    int week() const { return week_; }
    int settledWeek() const { return week_ - 1; }
    int day() const { return day_; }
    int hour() const { return hour_; }
    const char* dayName() const;
    std::string clockText() const;

    void setWeather(int w) { weather_ = (w == 1) ? 1 : 0; }
    int weather() const { return weather_; }
    const char* weatherName() const { return weather_ == 1 ? "雨" : "晴"; }

    bool canAct() const { return hour_ < kCurfewHour && !isSemesterOver(); }
    bool isSemesterOver() const { return week_ > weeks_; }

    void spendHours(int h, const std::string& tag = std::string()) {
        if (h > 0) hour_ += h;
        if (h > 0 && !tag.empty()) weeklyHours_[tag] += h;
    }
    const std::map<std::string, int>& weeklyHours() const { return weeklyHours_; }
    void clearWeeklyHours() { weeklyHours_.clear(); }

    bool advanceDay();

    void markStudied() { studiedThisWeek_ = true; }
    bool studiedThisWeek() const { return studiedThisWeek_; }
    bool lastWeekStudied() const { return lastWeekStudied_; }

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    int weeks_;
    int week_ = 1;
    int day_ = 0;
    int hour_ = kWakeHour;
    int weather_ = 0;
    bool studiedThisWeek_ = false;
    bool lastWeekStudied_ = false;
    std::map<std::string, int> weeklyHours_;
};
