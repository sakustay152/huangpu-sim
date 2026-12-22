// 功能导读  把这里的结构体当作字段清单。想追踪某个参数，先在 ConfigManager.cpp 找赋值，再查哪个系统读取同名字段。
//
// A02  林  把数据的类型先定下来
// 同一种商品在不同地点会有不同的价格系数。商品定义保存编号、占格和限购等字段，配置管理器用编号提供查询。
// 自测  找二手教材的编号，区分显示名称与程序用的标识。
#pragma once
// ============================================================
// [core/ConfigDefs] 配置数据结构（组长 A 维护）
// 数值与内容全部来自 data/*.json（数据驱动，分工 8.2），
// 本文件只定义"配置长什么样"，代码不硬编码任何数值/文案。
// ============================================================
#include <map>
#include <string>
#include <vector>

#include "util/Json.h"

// ---- balance.json：全局数值锚点（分工 3.4 表） ----
// struct 把有关联的资料放在一起。这里集中放开局和每周的规则。
struct BalanceDef {
    // int 表示整数。把开局金额的默认值设成 3000。
    int startMoney = 3000;        // 启动资金
    // 这个 250 代表每周支出。它与开局金额是两项不同的数据。
    int weeklyExpense = 250;      // 每周支出
    int targetMoney = 12000;      // 目标资产
    int weeks = 18;               // 学期总周数（16 教学周 + 2 考试周）
    int teachingWeeks = 16;       // 教学周数
    int midtermWeek = 8;          // 期中预警周
    int examStartWeek = 17;       // 考试周起始（第 17-18 周）
    int examStudyBonus = 3;       // 考试周图书馆冲刺加成
    int examVarianceRange = 6;    // 期末考试分数波动范围（平时分 ±N）
    int stockIndicatorSkill1 = 30; // 股力解锁：短期趋势指标
    int stockIndicatorSkill2 = 60; // 股力解锁：庄家动向指标
    int maxSlots = 30;            // 背包格数

    // ---- v2 时间系统：24 小时制，行动按"小时 + 体力"计费 ----
    int moveStamina = 5;          // 移动耗体力
    int moveHours = 1;            // 移动耗小时
    int studyStamina = 10;        // 学习耗体力
    int studyHours = 2;           // 学习耗小时
    int socialStamina = 5;        // 社交耗体力
    int socialHours = 2;          // 社交耗小时
    int affinityDecay = 2;        // 本周未社交的 NPC 好感自然衰减
    int workHours = 8;            // 一次打工班次（8 小时）
    int tradeHours = 1;           // 商品买卖一趟市场耗小时
    int learnStockHours = 2;      // 学股市知识耗小时
    int sleepFullHours = 8;       // 睡满该小时数 → 体力强制回满
    double insomniaChance = 0.10; // 睡觉失眠概率（等效睡眠时间 -2 小时）
    int insomniaPenaltyHours = 2;
    int faintHospitalFee = 50;    // 昏迷送校医院的诊疗费
    int faintMaxStaminaLoss = 15; // 昏迷扣除的体力上限（周结算恢复）
    // ---- 天气（v2：每天 roll，雨天更累、雨伞走俏） ----
    double rainChance = 0.30;         // 每天降雨概率
    int rainMoveStaminaExtra = 3;     // 雨天移动额外体力
    double umbrellaRainFactor = 1.5;  // 雨天雨伞价格系数

    int studyStart = 40;          // 平时分初始
    int studyGain = 3;            // 每次学习 +（v2：2 小时一节自习）
    int studyDecay = 4;           // 一周没学习 -
    int passScore = 60;           // 及格线
    int warnScore = 50;           // 期中警告线
    int scholarshipScore = 85;    // 奖学金平时分线
    int scholarship = 1000;       // 奖学金金额
    int retakeFee = 2000;         // 补考费
    // （v2：社交好感改由选项池给出 +5/0/-5；休息由"睡觉"机制取代）

    double eventChance = 0.22;    // 每次行动后随机事件概率
    double rumorAccuracy = 0.8;   // 情报准确率
    double trendAmp = 0.22;       // 周趋势幅度
    double noiseAmp = 0.06;       // 日噪声幅度
    double seasonAmp = 0.35;      // 需求期涨幅
    double marketInflationPerWeek = 0.005; // R2：每周通胀（期末约 +8.5%）
    double bulkDiscountRate = 0.95;        // R1：大宗交易折扣（单次 ≥ 阈值件）
    int bulkDiscountMinQty = 5;           // R1：大宗折扣最低件数

    std::map<std::string, std::pair<int, int>> jobs; // 地点→打工日薪区间
    // ---- 打工岗位与体力（C，W3） ----
    std::map<std::string, std::string> jobNames;   // 地点→岗位名（"default" 兜底）
    std::map<std::string, int>         jobStamina; // 地点→每次打工耗体力
    double lowEnergyPayRate = 0.5;                 // 低体力时工资系数
    // ---- 学业：熬夜（C，W4 用） ----
    int studyNightBonus = 3;                       // 熬夜比普通多 +3
    int studyNightStamina = 15;                    // 熬夜耗体力
    double kaoyanDiscount = 0.9;  // 学长线：考研资料进货折扣
    double innerTicketBonus = 1.25; // 学姐线：演出门票卖出加成
    double seniorWorkBonus = 1.2; // 学长线：打工日薪加成

    // ---- 炒股模拟器（灵感：bilibili 炒外汇模拟器；新手失败率调高） ----
    double stockStartPrice = 10.0;     // 标的「浦江文旅（SHU）」起始价
    double stockVolMin = 0.01;         // 单步最小波动
    double stockVolMax = 0.06;         // 单步最大波动
    double stockFailProb = 0.62;       // 持仓时下跌概率（庄家最爱大一新生）
    double stockCrashProb = 0.03;      // 黑天鹅暴跌概率
    double stockCrashDrop = 0.25;      // 暴跌幅度
    double stockBoomProb = 0.02;       // 暴涨概率
    double stockBoomRise = 0.30;       // 暴涨幅度
    double stockFeeRate = 0.005;       // 手续费率
    double stockLoanWeeklyRate = 0.05; // 融资周利率
    std::vector<int> stockLeverages = {1, 2, 5}; // 可选杠杆倍数
    // ---- 股力（学股市知识提升；决定 K 线倾向，但不保证赚钱/亏钱） ----
    int stockSkillStart = 5;           // 初始股力
    int stockSkillMax = 100;           // 股力上限
    double stockSkillFactor = 0.003;   // 每点股力降低的收阴概率
    double stockSkillFailFloor = 0.25; // 满股力时收阴概率下限（仍可能亏钱）
    int learnStockStaminaCost = 30;    // 学股市知识耗体力（大量）
    int learnStockGainMin = 6;         // 每次学到的股力下限
    int learnStockGainMax = 10;        // 每次学到的股力上限
    int caffeineStamina = 15;          // 咖啡提神恢复的体力（消耗 1 张咖啡券，不耗时间）
    int stockBarsKeep = 60;            // 保留的 K 线条数
    int stockIntraSteps = 6;           // 每根 K 线内部的子步数
    // ---- 股市仿真细节（v1.2.3 优化） ----
    double stockPriceLimit = 0.10;      // 涨跌停板幅度（±10%，收盘/最高/最低钳制）
    std::vector<double> stockRegimeVol = {0.6, 1.0, 1.6}; // 波动率三态系数（平静/常态/狂热）
    int stockSkillInsider = 80;         // 股力解锁：内幕嗅觉（被收割概率再降）
    double stockBreakerThreshold = 0.08;// 熔断触发阈值（单根涨跌幅）
    int stockBreakerBars = 2;           // 熔断冷静期 K 线数
    double stockBreakerVolFactor = 0.5; // 冷静期波动系数
    double stockGapChance = 0.35;       // 每日盘前跳空概率
    double stockGapMax = 0.03;          // 盘前跳空最大幅度
    double stockDivChance = 0.40;       // 周结算分红概率（持股时）
    double stockDivMin = 0.005;         // 每股派息比例下限
    double stockDivMax = 0.02;          // 每股派息比例上限
    double stockCommissionRate = 0.0008;// 佣金费率（双边，替代旧 0.5% 单一费率）
    int stockMinFee = 5;                // 最低佣金（元）
    double stockStampTax = 0.001;       // 印花税（仅卖出）
    double stockLoanRateX2 = 0.03;      // 杠杆 x2 周利率
    double stockLoanRateX5 = 0.08;      // 杠杆 x5 周利率
    // ---- 体力（所有行动共用；昏迷扣上限，周结算恢复） ----
    int staminaMax = 100;
    int staminaStockCost = 15;         // 每次买卖耗体力
    int staminaLowThreshold = 30;      // 低体力阈值
    double staminaLowFailBonus = 0.15; // 低体力时额外下跌概率
    // ---- 破产 ----
    int bankruptcyDebt = 3000;         // 欠债超过该值 → 《破产清算》结局
};

// ---- goods.json：商品定义 ----
struct GoodsDef {
    std::string id, name, category;
    int basePrice = 1;            // 基准价
    double spread = 0.08;         // 买卖价差
    int slots = 1;                // 每件占格
    int limitPerDay = 15;         // 每个销售地点的每日限购额度
    std::vector<std::string> soldAt;              // 有售地点
    std::map<std::string, double> locFactor;      // 地点价格系数（缺省 1.0）
    std::vector<int> peakWeeks;                   // 需求高峰周
    std::string desc;
};

// ---- locations.json：地点定义 ----
struct LocationDef {
    std::string id, name, desc;
    int fare = 2;                 // 移动到本地的路费
    std::string npcId;            // 驻地 NPC（可为空）
};

// ---- npcs.json：NPC 定义 ----
struct NpcDef {
    std::string id, name, home, intro;
};

// 同一段对话的开场、选项与接话一起抽取。界面只显示 text，不提前显示得分。
struct SocialChoice {
    std::string text;
    int delta;
    std::string reply;
};

struct SocialTopic {
    std::string prompt;
    std::vector<SocialChoice> choices;
    int minAffinity = 0;
};

struct SocialPoolDef {
    std::vector<SocialTopic> topics;
    std::string giftReply;
    std::string giftGoods;             // 专属赠礼（商品 id，消耗 1 件换好感）
    int giftAffinity = 8;              // 送礼好感
};

// ---- endings.json：结局定义 ----
struct EndingDef {
    std::string id, title, text;
    int priority = 99;            // 越小越优先判定
    std::vector<Json> conditions; // 条件 JSON（ConditionFactory 解释）
};

// ---- achievements.json：成就定义（条件复用 ConditionFactory） ----
struct AchievementDef {
    std::string id, name, desc;
    std::string hint;             // 获取条件的可读文本（仅解锁后展示）
    std::vector<Json> conditions; // 首次全部满足 → flag ach_<id>
};
