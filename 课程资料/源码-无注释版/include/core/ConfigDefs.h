#pragma once
#include <map>
#include <string>
#include <vector>

#include "util/Json.h"

struct BalanceDef {
    int startMoney = 3000;
    int weeklyExpense = 250;
    int targetMoney = 12000;
    int weeks = 18;
    int teachingWeeks = 16;
    int midtermWeek = 8;
    int examStartWeek = 17;
    int examStudyBonus = 3;
    int examVarianceRange = 6;
    int stockIndicatorSkill1 = 30;
    int stockIndicatorSkill2 = 60;
    int maxSlots = 30;

    int moveStamina = 5;
    int moveHours = 1;
    int studyStamina = 10;
    int studyHours = 2;
    int socialStamina = 5;
    int socialHours = 2;
    int affinityDecay = 2;
    int workHours = 8;
    int tradeHours = 1;
    int learnStockHours = 2;
    int sleepFullHours = 8;
    double insomniaChance = 0.10;
    int insomniaPenaltyHours = 2;
    int faintHospitalFee = 50;
    int faintMaxStaminaLoss = 15;
    double rainChance = 0.30;
    int rainMoveStaminaExtra = 3;
    double umbrellaRainFactor = 1.5;

    int studyStart = 40;
    int studyGain = 3;
    int studyDecay = 4;
    int passScore = 60;
    int warnScore = 50;
    int scholarshipScore = 85;
    int scholarship = 1000;
    int retakeFee = 2000;

    double eventChance = 0.22;
    double rumorAccuracy = 0.8;
    double trendAmp = 0.22;
    double noiseAmp = 0.06;
    double seasonAmp = 0.35;
    double marketInflationPerWeek = 0.005;
    double bulkDiscountRate = 0.95;
    int bulkDiscountMinQty = 5;

    std::map<std::string, std::pair<int, int>> jobs;
    std::map<std::string, std::string> jobNames;
    std::map<std::string, int>         jobStamina;
    double lowEnergyPayRate = 0.5;
    int studyNightBonus = 3;
    int studyNightStamina = 15;
    double kaoyanDiscount = 0.9;
    double innerTicketBonus = 1.25;
    double seniorWorkBonus = 1.2;

    double stockStartPrice = 10.0;
    double stockVolMin = 0.01;
    double stockVolMax = 0.06;
    double stockFailProb = 0.62;
    double stockCrashProb = 0.03;
    double stockCrashDrop = 0.25;
    double stockBoomProb = 0.02;
    double stockBoomRise = 0.30;
    double stockFeeRate = 0.005;
    double stockLoanWeeklyRate = 0.05;
    std::vector<int> stockLeverages = {1, 2, 5};
    int stockSkillStart = 5;
    int stockSkillMax = 100;
    double stockSkillFactor = 0.003;
    double stockSkillFailFloor = 0.25;
    int learnStockStaminaCost = 30;
    int learnStockGainMin = 6;
    int learnStockGainMax = 10;
    int caffeineStamina = 15;
    int stockBarsKeep = 60;
    int stockIntraSteps = 6;
    double stockPriceLimit = 0.10;
    std::vector<double> stockRegimeVol = {0.6, 1.0, 1.6};
    int stockSkillInsider = 80;
    double stockBreakerThreshold = 0.08;
    int stockBreakerBars = 2;
    double stockBreakerVolFactor = 0.5;
    double stockGapChance = 0.35;
    double stockGapMax = 0.03;
    double stockDivChance = 0.40;
    double stockDivMin = 0.005;
    double stockDivMax = 0.02;
    double stockCommissionRate = 0.0008;
    int stockMinFee = 5;
    double stockStampTax = 0.001;
    double stockLoanRateX2 = 0.03;
    double stockLoanRateX5 = 0.08;
    int staminaMax = 100;
    int staminaStockCost = 15;
    int staminaLowThreshold = 30;
    double staminaLowFailBonus = 0.15;
    int bankruptcyDebt = 3000;
};

struct GoodsDef {
    std::string id, name, category;
    int basePrice = 1;
    double spread = 0.08;
    int slots = 1;
    int limitPerDay = 15;
    std::vector<std::string> soldAt;
    std::map<std::string, double> locFactor;
    std::vector<int> peakWeeks;
    std::string desc;
};

struct LocationDef {
    std::string id, name, desc;
    int fare = 2;
    std::string npcId;
};

struct NpcDef {
    std::string id, name, home, intro;
};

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
    std::string giftGoods;
    int giftAffinity = 8;
};

struct EndingDef {
    std::string id, title, text;
    int priority = 99;
    std::vector<Json> conditions;
};

struct AchievementDef {
    std::string id, name, desc;
    std::string hint;
    std::vector<Json> conditions;
};
