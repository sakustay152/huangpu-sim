// 功能导读  一次自习只处理本次分数和模式。周末再根据学习记录、周次和成绩生成结算结果。
// 跨文件追踪  F10。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/player/StudySystem.h
//
// C07  玺  让工作与学习各自处理条件
// 工作按地点、人物好感与体力结算报酬，学习记录平时分与本周投入。周末再处理学习衰减和考试结果。
// 自测  把有自习和无自习的两周并排，对照结算前后的分数。
#include "player/StudySystem.h"

#include <algorithm>

#include "core/ConfigManager.h"
#include "player/Energy.h"
#include "util/JsonUtil.h"

StudySystem::StudySystem(const ConfigManager& cfg)
    : cfg_(cfg), score_(cfg.balance().studyStart) {}

void StudySystem::setScore(int v) { score_ = std::clamp(v, 0, 100); }

int StudySystem::study(StudyMode mode, EnergySystem& energy, int week, std::string& msg) {
    const BalanceDef& b = cfg_.balance();
    bool night = (mode == StudyMode::AllNighter);

    // 熬夜要体力；不够就退化成普通自习（文案告诉玩家）
    // F10.02  逻辑与会短路。只有选了刷夜，才尝试额外扣体力。额外消耗失败时把 night 改回假。
    const bool fellBack = night && !energy.spend(b.studyNightStamina);
    if (fellBack) night = false;

    // msg 每次都要重写：它是出参，调用方的 std::string 会复用
    msg = fellBack ? "太累了，熬夜看不进去，改成普通自习。"
                   : (night ? "在图书馆刷夜" : "泡了一天图书馆");

    // F10.03  把基础增分、实际采用的刷夜加分和考试周加分合并。后面以封顶后的分数差作为返回值。
    int gain = b.studyGain + (night ? b.studyNightBonus : 0);
    if (week >= b.examStartWeek) gain += b.examStudyBonus;   // 考试周冲刺

    const int before = score_;
    score_ = std::min(100, score_ + gain);
    return score_ - before;
}

StudyWeekOutcome StudySystem::onWeekEnd(int week, bool studiedThisWeek) {
    StudyWeekOutcome o;
    const BalanceDef& b = cfg_.balance();

    // 从第 2 周起，没学习才进入后面的扣分步骤。
    // F10.06  第一周不扣分。从第二周起，没学习时最多扣到零，防止平时分变成负数。
    if (week > 1 && !studiedThisWeek) {
        // 取规定扣分和已有分数中较小的一项，防止扣成负分。
        o.decay = std::min(b.studyDecay, score_);   // 不会扣成负数
        score_ -= o.decay;
    }
    if (week == b.midtermWeek && score_ < b.warnScore) o.midtermWarn = true;
    if (week == b.weeks) {
        o.examHeld = true;
        // 期末考试：得分 = 平时分 ± 考场波动（确定性伪随机，测试可复现；
        // 对玩家而言不可预测——平时分高也可能失手，低也可能超常发挥）
        const int range = std::max(1, b.examVarianceRange);
        // F10.07  用周数、成绩和学习标记计算临场浮动。相同输入可以复现结果，方便写期末测试。
        const int variance = ((week * 13 + score_ * 7 + (studiedThisWeek ? 5 : 0)) %
                              (2 * range + 1)) - range;
        o.examScore = std::clamp(score_ + variance, 0, 100);
        score_ = o.examScore; // 成绩以考试分为准记入学籍
        // F10.08  不及格和达到奖学金门槛分别写入结果对象。周结算读取它，再处理相应费用或收入。
        if (o.examScore < b.passScore) {
            failed_ = true;
            o.failedNow = true;
            o.retakeFee = b.retakeFee;
        } else if (o.examScore >= b.scholarshipScore) {
            o.scholarship = b.scholarship;
        }
    }
    return o;
}

Json StudySystem::toJson() const {
    return Json{{"score", score_}, {"failed", failed_}};
}

void StudySystem::fromJson(const Json& j) {
    score_ = std::clamp(ju::getOr(j, "score", score_), 0, 100);
    failed_ = ju::getOr(j, "failed", failed_);
}
