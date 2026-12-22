// 功能导读  一次自习只处理本次分数和模式。周末再根据学习记录、周次和成绩生成结算结果。
// 配套文件  src/player/StudySystem.cpp
//
// C07  玺  让工作与学习各自处理条件
// 工作按地点、人物好感与体力结算报酬，学习记录平时分与本周投入。周末再处理学习衰减和考试结果。
// 自测  把有自习和无自习的两周并排，对照结算前后的分数。
#pragma once
// ============================================================
// [player/StudySystem] 学业（组员 C）
// 分工 7.4：平时分/学习效率/期中期末判定/挂科。
// 约定：onWeekEnd 只改自己的分数与挂科标记，钱由 WeekSettlement 落地。
// ============================================================
#include <string>

#include "core/ISaveable.h"
#include "util/Json.h"

class ConfigManager;
class EnergySystem;

enum class StudyMode { Normal, AllNighter };

struct StudyWeekOutcome {
    // 学习也有自己的结果记录，decay 记没学习扣了几分。
    int decay = 0;              // 本周没学习扣的分
    bool midtermWarn = false;   // 第 8 周 < 50
    bool examHeld = false;      // 期末考试已举行（第 18 周）
    int examScore = -1;         // 考试得分 = 平时分 ± 考场波动（-1 = 未考试）
    bool failedNow = false;     // 第 18 周 考试 < 60
    int retakeFee = 0;          // 补考费
    int scholarship = 0;        // 考试 ≥ 85
};

class StudySystem : public ISaveable {
public:
    explicit StudySystem(const ConfigManager& cfg);

    int score() const { return score_; }
    bool failed() const { return failed_; }
    void setScore(int v);   // 旧档迁移/测试用，业务代码别调

    // 返回实际获得的分；体力不够熬夜时自动退化为普通学习，并写进 msg
    int study(StudyMode mode, EnergySystem& energy, int week, std::string& msg);

    // 周结算：扣分 + 期中/期末判定（只改自身状态）
    StudyWeekOutcome onWeekEnd(int week, bool studiedThisWeek);

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    const ConfigManager& cfg_;
    int score_;
    bool failed_ = false;
};
