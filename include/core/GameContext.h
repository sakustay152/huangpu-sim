// 功能导读  找出谁持有玩家与时钟，再看哪些对象由外部借给本局。新开、读档和销毁三个时刻尤其重要。
// 配套文件  src/core/GameContext.cpp
//
// A05  林  组装和销毁一局游戏
// 构造函数把玩家、市场、时钟等对象放进同一局。配置、随机数和消息总线从外部借用，销毁前先注销本局的订阅。
// 自测  切换存档后只发生一次交易，检查旧局没有再收到通知。
#pragma once
// ============================================================
// [core/GameContext] 游戏上下文 —— 组合根（组长 A 维护）
// 分工 7.2：把 Player(C)、Market(B)、EventScheduler(D)、TimeSystem(C)
// 等系统组合在一起；UI 与各系统通过 GameContext 的引用读写，
// 不反向依赖 UI；只做组合与转发，不写业务。
// 依赖注入：config/rng/bus 以引用注入，不用全局单例。
// ============================================================
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "util/Json.h"

class Player;
class Market;
class TimeSystem;
class EventScheduler;
class StoryFlags;
class NpcSystem;
class TradeSystem;
class StockSystem;
class EventBus;
class Random;
class ConfigManager;

class GameContext {
public:
    GameContext(const ConfigManager& config, Random& rng, EventBus& bus);
    ~GameContext();
    // 这里禁止把整个对局直接复制成第二份。= delete 在这里表示禁用这种写法。
    GameContext(const GameContext&) = delete;
    GameContext& operator=(const GameContext&) = delete;

    // 开新局：初始化各系统并广播 WeekStarted
    void initNewGame();

    // 存档聚合：把所有 ISaveable 系统打包成一个 JSON（SaveManager 落盘）
    Json toJson() const;
    // 从存档 JSON 恢复所有系统；失败抛异常（坏档由 SaveManager/Game 处理）
    void loadFromJson(const Json& save);

    // ---- 依赖注入的三大件 ----
    // 这一局借用已有的配置。& 表示引用，读到的还是那一份配置。
    const ConfigManager& config;
    Random& rng;
    EventBus& bus;

    // ---- 各系统（组合，生命周期与上下文一致） ----
    std::unique_ptr<Player> player;         // C：现金/背包/平时分
    std::unique_ptr<Market> market;         // B：行情
    std::unique_ptr<TimeSystem> time;       // C：周、星期与时刻
    std::unique_ptr<EventScheduler> events; // D：事件调度
    std::unique_ptr<StoryFlags> flags;      // D：剧情 flag
    std::unique_ptr<NpcSystem> npcs;        // D：好感
    std::unique_ptr<TradeSystem> trade;     // C：交易
    std::unique_ptr<StockSystem> stock;     // 炒股（手机随时交易，耗体力）

    // ---- 运行期共享状态 ----
    std::string locationId = "dorm";        // 当前地点
    std::vector<std::string> rumors;        // 本周看到的情报文本
    std::string lastFeedback;               // 最近一次行动的反馈（UI 显示用）

    // ---- 破产判定（炒股爆仓欠债） ----
    bool hasEnded() const; // 结算与读档共用同一终局判定
    bool isBankrupt() const;                // 欠债超过破产线
    void updateBankruptcyFlag();            // 欠债超线 → 设置 bankrupt flag

    // ---- 昏迷/宵禁（v2 时间系统统一入口） ----
    // hour >= 26 时触发：送校医院（扣钱+扣体力上限）、推进到次日 8:00、
    // 行情按天刷新、位置回宿舍。返回 true = 跨越了周日（调用方需周结算）。
    bool handleFaintAndAdvance(std::string& appendMsg);

    // ---- 新的一天（v2 统一入口） ----
    // roll 天气 + 行情按天刷新（限购/噪声）。任何跨天路径都必须调用。
    void handleNewDay();

    // ---- 成就检测（v2） ----
    // 遍历未解锁成就，条件全过 → 置 flag；返回本次新解锁的成就名（供反馈）
    std::vector<std::string> checkAchievements();
    int unlockedAchievementCount() const;
    bool redeemAchievementCode(const std::string& code);

private:
    void wireSubscriptions(); // EventBus 订阅（Observer 模式的接线处）
    std::vector<std::uint64_t> subscriptionIds_; // 析构时逐个退订，避免悬垂捕获
};
