// 功能导读  找出谁持有玩家与时钟，再看哪些对象由外部借给本局。新开、读档和销毁三个时刻尤其重要。
// 跨文件追踪  F03、F07、F11、F16、F17。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/core/GameContext.h
//
// A05  林  组装和销毁一局游戏
// 构造函数把玩家、市场、时钟等对象放进同一局。配置、随机数和消息总线从外部借用，销毁前先注销本局的订阅。
// 自测  切换存档后只发生一次交易，检查旧局没有再收到通知。
#include "core/GameContext.h"

#include "core/ConfigManager.h"
#include "core/DomainEvents.h"
#include "core/EventBus.h"
#include "core/Random.h"
#include "economy/Market.h"
#include "events/Condition.h"
#include "events/EventScheduler.h"
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "stock/StockSystem.h"
#include "time/TimeSystem.h"
#include "util/JsonUtil.h"
#include "util/StringUtils.h"
#include "core/ITimeListener.h"

GameContext::GameContext(const ConfigManager& config, Random& rng, EventBus& bus)
    // F03.05  冒号后是初始化列表。config、rng 和 bus 借用外部对象，它们要比这一局活得更久。
    : config(config), rng(rng), bus(bus) {
    // ---- 组合根：所有系统在这里组装（分工 7.2 GameContext 职责） ----
    // 为本局新建一名玩家，交给 player 管理。
    // F03.06  make_unique 创建玩家并交给这一局独占管理。下面的市场、时钟、人物等也由本局持有。
    player = std::make_unique<Player>(config);
    // 再为本局新建市场，交给 market 管理。
    market = std::make_unique<Market>(config, rng);
    time = std::make_unique<TimeSystem>(config);
    events = std::make_unique<EventScheduler>(config, rng);
    flags = std::make_unique<StoryFlags>();
    npcs = std::make_unique<NpcSystem>(config);
    trade = std::make_unique<TradeSystem>(config);
    stock = std::make_unique<StockSystem>(config, rng);

    events->buildFromConfig(); // 事件表随配置构建（新局/读档共用）

    wireSubscriptions();
}

GameContext::~GameContext() {
    // 摘掉本上下文注册的订阅：Player 随上下文析构，留着订阅就是悬垂指针
    // 对局结束前，逐个取消它登记的消息接收任务。
    // F03.10  这一段在销毁旧局时执行。先用编号撤掉回调，避免总线以后再通过 p 找到已释放的玩家。
    for (const std::uint64_t id : subscriptionIds_) bus.unsubscribe(id);
    subscriptionIds_.clear();
}

bool GameContext::hasEnded() const {
    // 看三个条件中有没有一个成立。过完学期、债务触发破产或体力上限归零，都会结束这一局。
    return time->isSemesterOver() || flags->has("bankrupt") || flags->has("sudden_death");
}

// 破产判定：钱包被炒股债务扣到破产线以下
bool GameContext::isBankrupt() const {
    return player->wallet().get() < -config.balance().bankruptcyDebt;
}

void GameContext::updateBankruptcyFlag() {
    if (isBankrupt()) flags->set("bankrupt");
    // 猝死判定：体力上限被昏迷扣到 0（重命名的历史包袱——方法现管两个危险 flag）
    if (player->energy().max() <= 0) flags->set("sudden_death");
}

// 耗时行动结束后检查时钟。到次日凌晨 2 点就按昏迷处理，包含市场成交。
bool GameContext::handleFaintAndAdvance(std::string& appendMsg) {
    // F11.05  这是另一条跨日路径。普通行动结束时若还不到宵禁，立即返回，避免每次行动都强制过夜。
    if (time->hour() < TimeSystem::kCurfewHour) return false;

    const BalanceDef& b = config.balance();
    // F11.06  诊疗费最多扣到手头现金用完，再降低体力上限、推进日期并送回宿舍。
    const int fee = std::clamp(player->wallet().get(), 0, b.faintHospitalFee);
    if (fee > 0) player->wallet().spend(fee);
    player->energy().reduceMax(b.faintMaxStaminaLoss);
    const bool weekAdvanced = time->advanceDay();
    locationId = "dorm"; // 被室友抬回宿舍
    updateBankruptcyFlag(); // 体力上限耗尽时立即结束，不再生成次日行情。
    handleNewDay(); // 新的一天：roll 天气 + 限购/噪声刷新
    appendMsg += "\n【昏迷】凌晨 2 点，你眼前一黑倒在原地……醒来时已躺在校医院"
                 "（诊疗费 -¥" + std::to_string(fee) +
                 "，体力上限 -" + std::to_string(b.faintMaxStaminaLoss) + "）";
    return weekAdvanced;
}

// 新的一天统一入口：roll 天气 + 行情按天刷新 + 股市盘前跳空
void GameContext::handleNewDay() {
    // F11.07  学期已结束就停止刷新。否则重新生成天气，通知市场换日，再更新虚拟行情。
    if (hasEnded()) return; // 期末不再生成下一天的天气、库存或行情
    time->setWeather(rng.chance(config.balance().rainChance) ? 1 : 0);
    ITimeListener& marketListener = *market;
    marketListener.onDayTick();
    market->applyWeather(time->weather());
    stock->onNewDay(*this); // 盘前跳空 + 快讯（每个新交易日一根跳空 K 线）
}

// 成就检测：条件复用 ConditionFactory（与事件/结局同一套体系）
std::vector<std::string> GameContext::checkAchievements() {
    std::vector<std::string> newly;
    for (const auto& a : config.achievements()) {
        const std::string flag = "ach_" + a.id;
        // F16.02  先跳过已有标记。对其余项目逐条测试条件，任一条件不满足就停止检查这一项。
        if (flags->has(flag)) continue;
        bool all = true;
        for (const auto& cj : a.conditions) {
            auto cond = ConditionFactory::create(cj);
            if (!cond->test(*this)) { all = false; break; }
        }
        if (all) {
            // F16.03  全部条件通过才记下标记，把成就名放进本次结果。外层循环仍可继续检查其他成就。
            flags->set(flag);
            newly.push_back(a.name);
        }
    }
    return newly;
}

int GameContext::unlockedAchievementCount() const {
    int count = 0;
    for (const auto& a : config.achievements())
        if (flags->has("ach_" + a.id)) ++count;
    return count;
}

bool GameContext::redeemAchievementCode(const std::string& code) {
    // F16.05  清理首尾空格并统一小写。暗码匹配时逐项设置和自然解锁相同的标记，结局判断仍有独立入口。
    if (strutil::toLower(strutil::trim(code)) != "shuall") return false;
    for (const auto& a : config.achievements()) flags->set("ach_" + a.id);
    return true;
}

// Observer 接线：交易完成 → 玩家自动记账（订阅方只依赖事件，不依赖发布方）
void GameContext::wireSubscriptions() {
    Player* p = player.get();
    subscriptionIds_.push_back(
        // F03.07  把成交消息和玩家回调配成一对，保存订阅编号。捕获的 p 指向本局玩家。
        bus.subscribe<TradeCompletedEvent>([p](const TradeCompletedEvent& e) {
            // F07.07  注册时保存的函数在收到消息后转交给玩家，市场无需了解玩家怎样更新自己的统计。
            p->onTradeCompleted(e);
        }));
}

void GameContext::initNewGame() {
    // F03.08  初始化时才发启动金并准备首日市场。读档需要恢复保存的余额，所以不能再发一次。
    player->wallet().add(config.balance().startMoney);
    market->syncWeek(1);
    market->onWeekStart(); // 第 1 周趋势
    market->onDayTick();   // 初始化首日行情和特惠
    market->rollRumor();   // 生成对第 2 周的情报
    rumors = market->rumorTexts();
    bus.publish(WeekStartedEvent{1});
}

// F17.01  各子系统把需要跨次保留的状态交给同一份 JSON。读回时按这些键分别恢复对象。
Json GameContext::toJson() const {
    return Json{
        {"meta", Json{{"location", locationId}, {"rumors", rumors}}},
        {"player", player->toJson()},
        {"market", market->toJson()},
        {"stock", stock->toJson()},
        {"time", time->toJson()},
        {"events", events->toJson()},
        {"flags", flags->toJson()},
        {"npcs", npcs->toJson()},
    };
}

void GameContext::loadFromJson(const Json& save) {
    if (save.contains("meta")) {
        locationId = ju::getOr<std::string>(save["meta"], "location", locationId);
        if (!config.location(locationId)) locationId = "dorm"; // 坏档兜底
        rumors.clear();
        if (save["meta"].contains("rumors") && save["meta"]["rumors"].is_array())
            for (const auto& r : save["meta"]["rumors"]) rumors.push_back(r.get<std::string>());
    }
    if (save.contains("player")) player->fromJson(save["player"]);
    if (save.contains("market")) market->fromJson(save["market"]);
    if (save.contains("stock")) stock->fromJson(save["stock"]);
    if (save.contains("time")) time->fromJson(save["time"]);
    if (save.contains("events")) events->fromJson(save["events"]);
    if (save.contains("flags")) flags->fromJson(save["flags"]);
    if (save.contains("npcs")) npcs->fromJson(save["npcs"]);
}
