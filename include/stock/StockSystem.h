// 功能导读  虚拟行情由规则更新。先读历史记录如何追加，再看试算和实际写入的界线，最后看哪些状态会随存档恢复。
// 配套文件  src/stock/StockSystem.cpp
//
// C08  玺  区分当前行情和历史记录
// 虚拟行情对象保存价格、持有状态和历史。界面读取这些记录绘制图表，重画窗口无需推进时间。
// 自测  在同一时刻刷新两次窗口，核对历史记录数。
#pragma once
// ============================================================
// [stock/StockSystem] 校园炒股模拟器（组长 A；玩法灵感：bilibili 炒外汇模拟器）
// - 虚构标的「浦江文旅（SHU）」：行情以 K 线（OHLCV 蜡烛）呈现，
//   每次行动 / 周日结算 / 每日开盘生成新 K 线（内部再走子步），StockScreen 渲染
// - 股力系统：玩家通过"学股市知识"（耗大量体力）提升股力，
//   股力越高 → 持仓时 K 线越偏向上涨；但永远保留亏钱可能（概率倾斜而非确定性）
//   股力 ≥30 解锁趋势指标、≥60 解锁庄家动向播报、≥80 内幕嗅觉（收阴概率再降）
// - 新手被收割：股力低时持仓下跌概率 stockFailProb（默认 62%）；
//   体力 < 阈值还硬炒，下跌概率再往上加
// - 杠杆融资（1x/2x/5x）：持仓净值 ≤ 0 强制平仓（爆仓），钱包可扣成负数；
//   融资负债按周计息（杠杆越高利息越高）；欠债超过 bankruptcyDebt → 《破产清算》结局
// - 股票成交不推进游戏时钟，但每次消耗体力（staminaStockCost）
// - 行情使用独立随机流（stockRng_）：不扰动主随机流，Bot 模拟校准不受影响
// - 仿真细节（v1.2.3 股市 20 轮优化）：
//   涨跌停板 ±10%、成交量为柱、波动率三态（平静/常态/狂热）、熔断冷静期、
//   盘前跳空快讯、周分红除息、佣金 + 印花税、追保预警、交易统计账本
// ============================================================
#include <string>
#include <vector>

#include "core/ConfigDefs.h"
#include "core/ISaveable.h"
#include "core/Random.h"
#include "player/TradeSystem.h" // TradeResult

class ConfigManager;
class GameContext;

// StockBar 是一条画图用的记录。
struct StockBar {
    // 用 o 保存开始值，可以带小数。
    double o = 0; // 开
    // 用 h 保存最高值。
    double h = 0; // 高
    double l = 0; // 低
    double c = 0; // 收
    double v = 0; // 成交量（股）
};

// A quote has no side effects. The GUI and execution path share share-count and fee rounding.
struct StockBuyQuote {
    int shares = 0, value = 0, commission = 0, cash = 0, loan = 0;
    bool tooLarge = false;
};
struct StockSaleQuote {
    long long commission = 0, stamp = 0, proceeds = 0;
};
class StockSystem : public ISaveable {
public:
    StockSystem(const ConfigManager& cfg, Random& rng);

    // ---- 时间驱动（Session/WeekSettlement/GameContext 调用） ----
    void onTick(GameContext& ctx);    // 生成一根新 K 线 + 爆仓检查 + 熔断/庄家播报
    void onNewDay(GameContext& ctx);  // 盘前跳空 + 快讯（每个新交易日一根跳空 K 线）
    long long chargeWeeklyInterest(); // 融资负债按周计息（杠杆分级利率），返回利息额
    double maybeDividend(GameContext& ctx); // 周分红除息（持股时随机派发，返回派现金额）

    // ---- 外部冲击（事件效果/测试用）：价格 ×= mult ----
    void applyExternalShock(GameContext& ctx, double mult);

    // ---- 玩家操作（买卖消耗体力，不推进时钟） ----
    StockBuyQuote quoteBuy(int yuan) const;
    StockSaleQuote quoteSale(int shares, double price) const;
    int maxBuyBudget(int cash) const;
    long long weeklyInterest(long long debt) const;
    double principal() const { return principal_; }
    TradeResult buy(GameContext& ctx, int yuan); // 投入 yuan 现金按当前杠杆买入
    TradeResult sellAll(GameContext& ctx);       // 清仓
    TradeResult cycleLeverage();                 // 按钮和快捷键只请求切到下一项
    TradeResult setLeverage(int lev);            // 空仓时切换杠杆

    // ---- 行情/持仓只读接口（UI 用） ----
    double price() const;                          // 现价 = 最新收盘价
    const std::vector<StockBar>& bars() const;     // K 线序列
    int shares() const;
    double avgCost() const;
    double costBasis() const;                      // 持仓总成本（ROE 分母）
    long long loan() const;
    int leverage() const;
    double positionValue() const;  // 持仓市值 = 股数 × 现价
    double equity() const;         // 净持仓 = 市值 - 融资负债
    double unrealizedPnl() const;  // 浮动盈亏（对总成本）
    int holdBars() const;          // 持仓经历过的 K 线数
    int marginCallLevel() const;   // 追保预警：0 安全 / 1 警告 / 2 追保通知
    int circuitBreakerBars() const;// 熔断冷静期剩余 K 线数（0 = 无）
    const std::vector<int>& leverageOptions() const;
    double effectiveFailProb(const GameContext& ctx) const; // 持仓时下一根 K 线收阴概率
    const std::string& notice() const; // 爆仓/熔断/快讯等系统提示（UI 显示）

    // 交易统计账本（R6）
    int roundTrips() const;    // 完整一买一卖的回合数
    int wins() const;          // 盈利回合数
    int losses() const;        // 亏损回合数
    long long totalFees() const;    // 累计手续费（佣金+印花税）
    long long realizedTotal() const; // 累计已实现盈亏

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    void step(GameContext& ctx, double close, const StockBar& bar); // 收出一根 K 线 + 记历史 + 爆仓检查
    void liquidate(GameContext& ctx);          // 强制平仓（可能产生债务）
    void rollRegime();                         // 波动率三态状态机

    const ConfigManager& cfg_;
    Random& rng_;         // 仅用于构造时给行情流播种
    Random stockRng_;     // 行情独立随机流（不扰动主流 → Bot 模拟校准不变）
    double price_;        // 现价 = 最新收盘价
    std::vector<StockBar> bars_;
    int shares_ = 0;
    double costBasis_ = 0.0;      // 持仓总成本（买入价 × 股数，含融资部分）
    double principal_ = 0.0;      // 自有本金累计（实付现金 + 买入手续费）
    long long loan_ = 0;          // 融资负债（元）
    int leverageIndex_ = 0;
    std::string notice_;
    // ---- 仿真状态（v1.2.3） ----
    int regime_ = 1;        // 波动率状态：0 平静 / 1 常态 / 2 狂热
    int regimeBars_ = 10;   // 当前状态剩余 K 线数
    int breaker_ = 0;       // 熔断冷静期剩余 K 线数
    int holdBars_ = 0;      // 持仓经历过的 K 线数
    int roundTrips_ = 0;    // 交易统计账本
    int wins_ = 0;
    int losses_ = 0;
    long long totalFees_ = 0;
    long long realizedTotal_ = 0;
};
