// 功能导读  读配置时先建立定义，再核对互相引用的编号。例如 social.json 里的礼物要能关联到 goods.json 的商品。
// 跨文件追踪  F03。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/core/ConfigManager.h
//
// A03  林  尽早发现配置错误
// 先读基础数据，再核对引用它们的地点、商品和事件。缺失引用会影响后续所有对局，因此在加载期拦截。
// 自测  找一处不认识的编号会触发的错误，解释为什么要在开局前检查。
#include "core/ConfigManager.h"

#include <algorithm>
#include <stdexcept>

#include "util/JsonUtil.h"

ConfigManager::ConfigManager(const std::string& dataDir) : dataDir_(dataDir) {
    // F03.02  配置管理器先读规则参数，再读商品、地点、同学与剧情。载入完成后再核对跨文件引用。
    loadBalance();
    // 先把商品资料读进来。
    loadGoods();
    // 接着读地点资料。
    loadLocations();
    loadNpcs();
    loadEndings();
    loadEvents();
    loadSocialPools();
    loadAchievements();

    // ---- 交叉校验：引用完整性 ----
    for (const auto& g : goods_) {
        if (g.basePrice <= 0) fail("商品 " + g.id + " 基准价必须为正");
        if (g.slots <= 0) fail("商品 " + g.id + " 占格必须为正");
        if (g.limitPerDay <= 0) fail("商品 " + g.id + " 限购必须为正");
        if (g.soldAt.empty()) fail("商品 " + g.id + " 没有任何有售地点");
        // for 表示逐个查看。某件商品在哪里卖，就逐个看这些地点。
        // F03.03  逐个查商品的售卖地点。写错编号会在加载期报错，避免玩家打开市场才发现资料缺失。
        for (const auto& loc : g.soldAt)
            // 感叹号表示没有找到。若商品写了不存在的地点，就报错指出问题。
            if (!location(loc)) fail("商品 " + g.id + " 引用了不存在的地点 " + loc);
        for (const auto& [loc, f] : g.locFactor)
            if (!location(loc)) fail("商品 " + g.id + " 的价格系数引用了不存在的地点 " + loc);
    }
    for (const auto& n : npcs_)
        if (!location(n.home)) fail("NPC " + n.id + " 的驻地不存在: " + n.home);
    for (const auto& [loc, range] : balance_.jobs)
        if (!location(loc)) fail("balance.json jobs 引用了不存在的地点 " + loc);
    for (const auto& kv : balance_.jobNames)
        if (kv.first != "default" && !location(kv.first))
            fail("balance.json jobNames 引用了不存在的地点 " + kv.first);
    for (const auto& kv : balance_.jobStamina)
        if (kv.first != "default" && !location(kv.first))
            fail("balance.json jobStamina 引用了不存在的地点 " + kv.first);
    if (balance_.weeks <= 0) fail("周数必须为正");
    // R18：股市/市场数值合法性（fail fast，配置错误启动即暴露）
    if (balance_.stockPriceLimit <= 0 || balance_.stockPriceLimit > 0.25)
        fail("balance.json stockPriceLimit 必须在 (0, 0.25] 内");
    if (balance_.stockDivMin > balance_.stockDivMax)
        fail("balance.json stockDivMin 不能大于 stockDivMax");
    if (balance_.stockCommissionRate < 0 || balance_.stockStampTax < 0 ||
        balance_.stockMinFee < 0)
        fail("balance.json 费率/最低手续费不能为负");
    if (balance_.stockLoanRateX2 < 0 || balance_.stockLoanRateX5 < 0 ||
        balance_.stockLoanWeeklyRate < 0)
        fail("balance.json 融资利率不能为负");
    if (balance_.stockBreakerThreshold <= 0 || balance_.stockBreakerThreshold > 0.5)
        fail("balance.json stockBreakerThreshold 必须在 (0, 0.5] 内");
    if (balance_.stockBreakerBars < 0) fail("balance.json stockBreakerBars 不能为负");
    if (balance_.marketInflationPerWeek < 0) fail("balance.json 通胀率不能为负");
    if (balance_.bulkDiscountRate <= 0 || balance_.bulkDiscountRate > 1)
        fail("balance.json bulkDiscountRate 必须在 (0, 1] 内");
    if (balance_.bulkDiscountMinQty < 1) fail("balance.json bulkDiscountMinQty 必须 ≥1");
    for (const auto& [npcId, pool] : socialPools_) {
        if (!npc(npcId)) fail("social.json 引用了不存在的 NPC " + npcId);
        if (pool.topics.empty()) fail("social.json 缺少话题：" + npcId);
        bool accessible = false;
        for (const auto& topic : pool.topics) {
            if (topic.minAffinity < 0 || topic.minAffinity > 100 || topic.prompt.empty())
                fail("social.json 话题开场或好感要求无效：" + npcId);
            if (topic.minAffinity == 0) accessible = true;
        }
        if (!accessible) fail("social.json 需要至少一个初次见面就能聊的话题：" + npcId);
        if (!pool.giftGoods.empty() && !goods(pool.giftGoods))
            fail("social.json 赠礼物品不存在：" + pool.giftGoods);
    }
}

std::string ConfigManager::pathOf(const char* name) const {
    return dataDir_ + "/" + name;
}

[[noreturn]] void ConfigManager::fail(const std::string& what) const {
    throw std::runtime_error("[数据校验失败] " + what);
}

void ConfigManager::loadBalance() {
    Json j = ju::loadFile(pathOf("balance.json"));
    balance_.startMoney   = ju::getOr(j, "startMoney", 3000);
    balance_.weeklyExpense = ju::getOr(j, "weeklyExpense", 250);
    balance_.targetMoney  = ju::getOr(j, "targetMoney", 12000);
    balance_.weeks        = ju::getOr(j, "weeks", 18);
    balance_.teachingWeeks = ju::getOr(j, "teachingWeeks", 16);
    balance_.midtermWeek  = ju::getOr(j, "midtermWeek", 8);
    balance_.examStartWeek = ju::getOr(j, "examStartWeek", 17);
    balance_.examStudyBonus = ju::getOr(j, "examStudyBonus", 3);
    balance_.examVarianceRange = ju::getOr(j, "examVarianceRange", 6);
    balance_.stockIndicatorSkill1 = ju::getOr(j, "stockIndicatorSkill1", 30);
    balance_.stockIndicatorSkill2 = ju::getOr(j, "stockIndicatorSkill2", 60);
    balance_.maxSlots     = ju::getOr(j, "maxSlots", 30);
    balance_.studyStart   = ju::getOr(j, "studyStart", 40);
    balance_.studyGain    = ju::getOr(j, "studyGain", 3);
    balance_.studyDecay   = ju::getOr(j, "studyDecay", 4);
    balance_.passScore    = ju::getOr(j, "passScore", 60);
    balance_.warnScore    = ju::getOr(j, "warnScore", 50);
    balance_.scholarshipScore = ju::getOr(j, "scholarshipScore", 85);
    balance_.scholarship  = ju::getOr(j, "scholarship", 1000);
    balance_.retakeFee    = ju::getOr(j, "retakeFee", 2000);
    balance_.eventChance  = ju::getOr(j, "eventChance", 0.22);
    balance_.rumorAccuracy = ju::getOr(j, "rumorAccuracy", 0.8);
    balance_.trendAmp     = ju::getOr(j, "trendAmp", 0.22);
    balance_.noiseAmp     = ju::getOr(j, "noiseAmp", 0.06);
    balance_.seasonAmp    = ju::getOr(j, "seasonAmp", 0.35);
    balance_.kaoyanDiscount   = ju::getOr(j, "kaoyanDiscount", 0.9);
    balance_.innerTicketBonus = ju::getOr(j, "innerTicketBonus", 1.25);
    balance_.seniorWorkBonus  = ju::getOr(j, "seniorWorkBonus", 1.2);

    // 炒股模拟器
    balance_.stockStartPrice = ju::getOr(j, "stockStartPrice", 10.0);
    balance_.stockVolMin     = ju::getOr(j, "stockVolMin", 0.01);
    balance_.stockVolMax     = ju::getOr(j, "stockVolMax", 0.06);
    balance_.stockFailProb   = ju::getOr(j, "stockFailProb", 0.62);
    balance_.stockCrashProb  = ju::getOr(j, "stockCrashProb", 0.03);
    balance_.stockCrashDrop  = ju::getOr(j, "stockCrashDrop", 0.25);
    balance_.stockBoomProb   = ju::getOr(j, "stockBoomProb", 0.02);
    balance_.stockBoomRise   = ju::getOr(j, "stockBoomRise", 0.30);
    balance_.stockFeeRate    = ju::getOr(j, "stockFeeRate", 0.005);
    balance_.stockLoanWeeklyRate = ju::getOr(j, "stockLoanWeeklyRate", 0.05);
    balance_.stockLeverages.clear();
    if (j.contains("stockLeverages") && j["stockLeverages"].is_array())
        for (const auto& l : j["stockLeverages"])
            balance_.stockLeverages.push_back(l.get<int>());
    if (balance_.stockLeverages.empty()) balance_.stockLeverages = {1, 2, 5};

    // 股力
    balance_.stockSkillStart     = ju::getOr(j, "stockSkillStart", 5);
    balance_.stockSkillMax       = ju::getOr(j, "stockSkillMax", 100);
    balance_.stockSkillFactor    = ju::getOr(j, "stockSkillFactor", 0.003);
    balance_.stockSkillFailFloor = ju::getOr(j, "stockSkillFailFloor", 0.25);
    balance_.learnStockStaminaCost = ju::getOr(j, "learnStockStaminaCost", 30);
    balance_.learnStockGainMin   = ju::getOr(j, "learnStockGainMin", 6);
    balance_.learnStockGainMax   = ju::getOr(j, "learnStockGainMax", 10);
    balance_.caffeineStamina     = ju::getOr(j, "caffeineStamina", 15);
    balance_.stockBarsKeep       = ju::getOr(j, "stockBarsKeep", 60);
    balance_.stockIntraSteps     = ju::getOr(j, "stockIntraSteps", 6);
    // 股市仿真细节（v1.2.3 优化）
    balance_.stockPriceLimit     = ju::getOr(j, "stockPriceLimit", 0.10);
    balance_.stockRegimeVol.clear();
    if (j.contains("stockRegimeVol") && j["stockRegimeVol"].is_array())
        for (const auto& v : j["stockRegimeVol"])
            balance_.stockRegimeVol.push_back(v.get<double>());
    if (balance_.stockRegimeVol.size() != 3)
        balance_.stockRegimeVol = {0.6, 1.0, 1.6}; // 坏数据兜底
    balance_.stockSkillInsider   = ju::getOr(j, "stockSkillInsider", 80);
    balance_.stockBreakerThreshold = ju::getOr(j, "stockBreakerThreshold", 0.08);
    balance_.stockBreakerBars    = ju::getOr(j, "stockBreakerBars", 2);
    balance_.stockBreakerVolFactor = ju::getOr(j, "stockBreakerVolFactor", 0.5);
    balance_.stockGapChance      = ju::getOr(j, "stockGapChance", 0.35);
    balance_.stockGapMax         = ju::getOr(j, "stockGapMax", 0.03);
    balance_.stockDivChance      = ju::getOr(j, "stockDivChance", 0.40);
    balance_.stockDivMin         = ju::getOr(j, "stockDivMin", 0.005);
    balance_.stockDivMax         = ju::getOr(j, "stockDivMax", 0.02);
    balance_.stockCommissionRate = ju::getOr(j, "stockCommissionRate", 0.0008);
    balance_.stockMinFee         = ju::getOr(j, "stockMinFee", 5);
    balance_.stockStampTax       = ju::getOr(j, "stockStampTax", 0.001);
    balance_.stockLoanRateX2     = ju::getOr(j, "stockLoanRateX2", 0.03);
    balance_.stockLoanRateX5     = ju::getOr(j, "stockLoanRateX5", 0.08);
    balance_.marketInflationPerWeek = ju::getOr(j, "marketInflationPerWeek", 0.005);
    balance_.bulkDiscountRate    = ju::getOr(j, "bulkDiscountRate", 0.95);
    balance_.bulkDiscountMinQty  = ju::getOr(j, "bulkDiscountMinQty", 5);

    // 体力
    balance_.staminaMax           = ju::getOr(j, "staminaMax", 100);
    balance_.staminaStockCost     = ju::getOr(j, "staminaStockCost", 15);
    balance_.staminaLowThreshold  = ju::getOr(j, "staminaLowThreshold", 30);
    balance_.staminaLowFailBonus  = ju::getOr(j, "staminaLowFailBonus", 0.15);
    balance_.bankruptcyDebt       = ju::getOr(j, "bankruptcyDebt", 3000);

    // v2 时间系统：行动按"小时 + 体力"计费
    balance_.moveStamina        = ju::getOr(j, "moveStamina", 5);
    balance_.moveHours          = ju::getOr(j, "moveHours", 1);
    balance_.studyStamina       = ju::getOr(j, "studyStamina", 10);
    balance_.studyHours         = ju::getOr(j, "studyHours", 2);
    balance_.socialStamina      = ju::getOr(j, "socialStamina", 5);
    balance_.socialHours        = ju::getOr(j, "socialHours", 2);
    balance_.affinityDecay      = ju::getOr(j, "affinityDecay", 2);
    balance_.workHours          = ju::getOr(j, "workHours", 8);
    balance_.tradeHours         = ju::getOr(j, "tradeHours", 1);
    balance_.learnStockHours    = ju::getOr(j, "learnStockHours", 2);
    balance_.sleepFullHours     = ju::getOr(j, "sleepFullHours", 8);
    balance_.insomniaChance     = ju::getOr(j, "insomniaChance", 0.10);
    balance_.insomniaPenaltyHours = ju::getOr(j, "insomniaPenaltyHours", 2);
    balance_.faintHospitalFee     = ju::getOr(j, "faintHospitalFee", 50);
    balance_.faintMaxStaminaLoss  = ju::getOr(j, "faintMaxStaminaLoss", 15);

    // 天气（v2）
    balance_.rainChance           = ju::getOr(j, "rainChance", 0.30);
    balance_.rainMoveStaminaExtra = ju::getOr(j, "rainMoveStaminaExtra", 3);
    balance_.umbrellaRainFactor   = ju::getOr(j, "umbrellaRainFactor", 1.5);

    if (j.contains("jobs") && j["jobs"].is_object()) {
        for (auto it = j["jobs"].begin(); it != j["jobs"].end(); ++it) {
            if (it.value().is_array() && it.value().size() >= 2)
                balance_.jobs[it.key()] = {it.value()[0].get<int>(), it.value()[1].get<int>()};
        }
    }
    if (j.contains("jobNames") && j["jobNames"].is_object())
        for (auto it = j["jobNames"].begin(); it != j["jobNames"].end(); ++it)
            balance_.jobNames[it.key()] = it.value().get<std::string>();
    if (j.contains("jobStamina") && j["jobStamina"].is_object())
        for (auto it = j["jobStamina"].begin(); it != j["jobStamina"].end(); ++it)
            balance_.jobStamina[it.key()] = it.value().get<int>();

    balance_.lowEnergyPayRate  = ju::getOr(j, "lowEnergyPayRate", 0.5);
    balance_.studyNightBonus   = ju::getOr(j, "studyNightBonus", 3);
    balance_.studyNightStamina = ju::getOr(j, "studyNightStamina", 15);
}

// A04  林  让一份配置服务多局游戏
// 加载时把字段转换成明确的数值或列表。查询接口返回定义，对局自己保存余额、进度等会变的值。
// 自测  比较两局的初始值和实时余额，指出哪份数据可以共享。
void ConfigManager::loadGoods() {
    // 打开 goods.json。这个文件存放商品资料。
    Json j = ju::loadFile(pathOf("goods.json"));
    if (!j.is_array()) fail("goods.json 顶层必须是数组");
    // 循环每次取出一件商品，暂时叫它 e。
    for (const auto& e : j) {
        GoodsDef g;
        // 将这件商品的编号写到 g.id。例如 used_book 代表二手教材。
        g.id         = ju::getOr<std::string>(e, "id", "");
        // 读取名字。找不到名字时，用前一步的编号代替。
        g.name       = ju::getOr<std::string>(e, "name", g.id);
        g.category   = ju::getOr<std::string>(e, "category", "");
        g.basePrice  = ju::getOr(e, "basePrice", 1);
        g.spread     = ju::getOr(e, "spread", 0.08);
        g.slots      = ju::getOr(e, "slots", 1);
        g.limitPerDay = ju::getOr(e, "limitPerDay", 15);
        g.desc       = ju::getOr<std::string>(e, "desc", "");
        if (g.id.empty()) fail("goods.json 存在缺少 id 的商品");
        if (e.contains("soldAt") && e["soldAt"].is_array())
            for (const auto& s : e["soldAt"]) g.soldAt.push_back(s.get<std::string>());
        if (e.contains("locFactor") && e["locFactor"].is_object())
            for (auto it = e["locFactor"].begin(); it != e["locFactor"].end(); ++it)
                g.locFactor[it.key()] = it.value().get<double>();
        if (e.contains("peakWeeks") && e["peakWeeks"].is_array())
            for (const auto& w : e["peakWeeks"]) g.peakWeeks.push_back(w.get<int>());
        goods_.push_back(std::move(g));
    }
    if (goods_.empty()) fail("goods.json 没有任何商品");
}

void ConfigManager::loadLocations() {
    Json j = ju::loadFile(pathOf("locations.json"));
    if (!j.is_array()) fail("locations.json 顶层必须是数组");
    for (const auto& e : j) {
        LocationDef l;
        l.id    = ju::getOr<std::string>(e, "id", "");
        l.name  = ju::getOr<std::string>(e, "name", l.id);
        l.desc  = ju::getOr<std::string>(e, "desc", "");
        l.fare  = ju::getOr(e, "fare", 2);
        l.npcId = ju::getOr<std::string>(e, "npcId", "");
        if (l.id.empty()) fail("locations.json 存在缺少 id 的地点");
        locations_.push_back(std::move(l));
    }
    if (locations_.empty()) fail("locations.json 没有任何地点");
}

void ConfigManager::loadNpcs() {
    Json j = ju::loadFile(pathOf("npcs.json"));
    if (!j.is_array()) return;
    for (const auto& e : j) {
        NpcDef n;
        n.id    = ju::getOr<std::string>(e, "id", "");
        n.name  = ju::getOr<std::string>(e, "name", n.id);
        n.home  = ju::getOr<std::string>(e, "home", "");
        n.intro = ju::getOr<std::string>(e, "intro", "");
        if (!n.id.empty()) npcs_.push_back(std::move(n));
    }
}

void ConfigManager::loadEndings() {
    Json j = ju::loadFile(pathOf("endings.json"));
    if (!j.is_array()) fail("endings.json 顶层必须是数组");
    for (const auto& e : j) {
        EndingDef d;
        d.id       = ju::getOr<std::string>(e, "id", "");
        d.title    = ju::getOr<std::string>(e, "title", d.id);
        d.text     = ju::getOr<std::string>(e, "text", "");
        d.priority = ju::getOr(e, "priority", 99);
        if (e.contains("conditions") && e["conditions"].is_array())
            for (const auto& c : e["conditions"]) d.conditions.push_back(c);
        if (!d.id.empty()) endings_.push_back(std::move(d));
    }
    if (endings_.empty()) fail("endings.json 至少需要一个结局");
}

void ConfigManager::loadEvents() {
    rawEvents_ = ju::loadFile(pathOf("events.json"));
    if (!rawEvents_.is_array()) fail("events.json 顶层必须是数组");
}

void ConfigManager::loadSocialPools() {
    Json j = ju::loadFile(pathOf("social.json"));
    if (!j.is_object()) fail("social.json 顶层必须是对象（npcId → 池）");
    for (auto it = j.begin(); it != j.end(); ++it) {
        SocialPoolDef pool;
        const Json& p = it.value();
        if (p.contains("topics")) {
            if (!p.at("topics").is_array()) fail("social.json 的 topics 必须是数组：" + it.key());
            for (const auto& row : p.at("topics")) {
                SocialTopic topic;
                topic.prompt = row.at("prompt").get<std::string>();
                topic.minAffinity = ju::getOr(row, "minAffinity", 0);
                auto add = [&](const char* kind, int delta) {
                    const auto& branch = row.at(kind);
                    const auto text = branch.at("text").get<std::string>();
                    const auto reply = branch.at("reply").get<std::string>();
                    if (text.empty() || reply.empty())
                        fail("social.json 缺少选项或回应：" + it.key() + " " + kind);
                    for (const auto& existing : topic.choices)
                        if (existing.text == text) fail("social.json 同一话题选项重复：" + it.key());
                    topic.choices.push_back({text, delta, reply});
                };
                add("positive", 5);
                add("neutral", 0);
                add("negative", -5);
                pool.topics.push_back(std::move(topic));
            }
        } else {
            // 旧版配置只有三组独立字符串，按序组合，兼容旧资源包。
            const auto a = p.at("positive").get<std::vector<std::string>>();
            const auto b = p.at("neutral").get<std::vector<std::string>>();
            const auto c = p.at("negative").get<std::vector<std::string>>();
            if (a.empty() || b.empty() || c.empty()) fail("social.json 选项不能为空：" + it.key());
            for (size_t i=0; i<std::max({a.size(),b.size(),c.size()}); ++i)
                pool.topics.push_back({"今天想一起做点什么？", {
                    {a[i%a.size()],5,{}}, {b[i%b.size()],0,{}}, {c[i%c.size()],-5,{}}}});
        }
        if (p.contains("gift") && p["gift"].is_object()) {
            pool.giftReply = ju::getOr<std::string>(p["gift"], "reply", "");
            pool.giftGoods = ju::getOr<std::string>(p["gift"], "goods", "");
            pool.giftAffinity = ju::getOr(p["gift"], "affinity", 8);
        }
        socialPools_[it.key()] = std::move(pool);
    }
}

const SocialPoolDef* ConfigManager::socialPool(const std::string& npcId) const {
    auto it = socialPools_.find(npcId);
    return it == socialPools_.end() ? nullptr : &it->second;
}

void ConfigManager::loadAchievements() {
    Json j = ju::loadFile(pathOf("achievements.json"));
    if (!j.is_object()) fail("achievements.json 顶层必须是对象（成就 id → 定义）");
    for (auto it = j.begin(); it != j.end(); ++it) {
        AchievementDef a;
        a.id = it.key();
        const Json& p = it.value();
        a.name  = ju::getOr<std::string>(p, "name", a.id);
        a.desc  = ju::getOr<std::string>(p, "desc", "");
        a.hint  = ju::getOr<std::string>(p, "hint", a.desc); // 缺省回退为 desc
        if (p.contains("conditions") && p["conditions"].is_array())
            for (const auto& c : p["conditions"]) a.conditions.push_back(c);
        if (a.conditions.empty()) fail("成就 " + a.id + " 没有任何条件");
        achievements_.push_back(std::move(a));
    }
}

const GoodsDef* ConfigManager::goods(const std::string& id) const {
    for (const auto& g : goods_)
        if (g.id == id) return &g;
    return nullptr;
}

const LocationDef* ConfigManager::location(const std::string& id) const {
    for (const auto& l : locations_)
        if (l.id == id) return &l;
    return nullptr;
}

const NpcDef* ConfigManager::npc(const std::string& id) const {
    for (const auto& n : npcs_)
        if (n.id == id) return &n;
    return nullptr;
}
