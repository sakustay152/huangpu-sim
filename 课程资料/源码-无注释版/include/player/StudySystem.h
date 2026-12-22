#pragma once
#include <string>

#include "core/ISaveable.h"
#include "util/Json.h"

class ConfigManager;
class EnergySystem;

enum class StudyMode { Normal, AllNighter };

struct StudyWeekOutcome {
    int decay = 0;
    bool midtermWarn = false;
    bool examHeld = false;
    int examScore = -1;
    bool failedNow = false;
    int retakeFee = 0;
    int scholarship = 0;
};

class StudySystem : public ISaveable {
public:
    explicit StudySystem(const ConfigManager& cfg);

    int score() const { return score_; }
    bool failed() const { return failed_; }
    void setScore(int v);

    int study(StudyMode mode, EnergySystem& energy, int week, std::string& msg);

    StudyWeekOutcome onWeekEnd(int week, bool studiedThisWeek);

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const ConfigManager& cfg_;
    int score_;
    bool failed_ = false;
};
