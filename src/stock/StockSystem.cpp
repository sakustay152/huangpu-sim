// 功能导读  虚拟行情由规则更新。先读历史记录如何追加，再看试算和实际写入的界线，最后看哪些状态会随存档恢复。
// 跨文件追踪  F19、F20。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/stock/StockSystem.h
//
// C08  玺  区分当前行情和历史记录
// 虚拟行情对象保存价格、持有状态和历史。界面读取这些记录绘制图表，重画窗口无需推进时间。
// 自测  在同一时刻刷新两次窗口，核对历史记录数。
#include "stock/StockSystem.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdio>

#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "player/Player.h"
#include "story/StoryFlags.h"
#include "util/JsonUtil.h"

namespace {
std::string fmtPrice(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}
} // namespace

StockSystem::StockSystem(const ConfigManager& cfg, Random& rng)
    : cfg_(cfg),
      rng_(rng),
      stockRng_(rng.next()), // 行情独立随机流：一次播种，不扰动主流
      // 先从游戏配置读出起始值。
      price_(cfg.balance().stockStartPrice) {
    // 准备第一条记录，叫 first。
    StockBar first;
    // 开局还没发生变化，把同一个起始值填入四个位置。
    first.o = first.h = first.l = first.c = price_;
    // 把第一条记录加到列表末尾。
    bars_.push_back(first);
}

double StockSystem::price() const { return price_; }
const std::vector<StockBar>& StockSystem::bars() const { return bars_; }
int StockSystem::shares() const { return shares_; }
double StockSystem::avgCost() const { return shares_ > 0 ? costBasis_ / shares_ : 0.0; }
double StockSystem::costBasis() const { return costBasis_; }
long long StockSystem::loan() const { return loan_; }
int StockSystem::leverage() const { return cfg_.balance().stockLeverages[leverageIndex_]; }
double StockSystem::positionValue() const { return shares_ * price_; }
double StockSystem::equity() const { return positionValue() - static_cast<double>(loan_); }
double StockSystem::unrealizedPnl() const { return positionValue() - costBasis_; }
int StockSystem::holdBars() const { return holdBars_; }
int StockSystem::circuitBreakerBars() const { return breaker_; }
int StockSystem::roundTrips() const { return roundTrips_; }
int StockSystem::wins() const { return wins_; }
int StockSystem::losses() const { return losses_; }
long long StockSystem::totalFees() const { return totalFees_; }
long long StockSystem::realizedTotal() const { return realizedTotal_; }
const std::vector<int>& StockSystem::leverageOptions() const { return cfg_.balance().stockLeverages; }
const std::string& StockSystem::notice() const { return notice_; }

// R7：追保预警 —— 持仓净值相对自有本金的比值分级
int StockSystem::marginCallLevel() const {
    if (shares_ <= 0 || principal_ <= 0) return 0;
    const double r = equity() / principal_;
    if (r <= 0.35) return 2; // 追保通知：再跌就要爆仓了
    if (r <= 0.60) return 1; // 警告：浮亏过半
    return 0;
}

double StockSystem::effectiveFailProb(const GameContext& ctx) const {
    const BalanceDef& b = cfg_.balance();
    // 股力越高，持仓时下一根 K 线收阴概率越低（但永远保底 25%，不会稳赚）
    double p = b.stockFailProb - ctx.player->stockSkill() * b.stockSkillFactor;
    p = std::max(p, b.stockSkillFailFloor);
    if (ctx.player->energy().isLow()) p += b.staminaLowFailBonus;
    return std::min(p, 0.95);
}

void StockSystem::rollRegime() {
    // R4：波动率三态状态机（平静/常态/狂热），随机游走并持续若干根 K 线
    regime_ = static_cast<int>(stockRng_.next() % 3);
    regimeBars_ = 8 + static_cast<int>(stockRng_.next() % 12);
}

void StockSystem::onTick(GameContext& ctx) {
    const BalanceDef& b = cfg_.balance();
    bool holding = shares_ > 0;
    double failP = holding ? effectiveFailProb(ctx) : 0.5;
    // R8：内幕嗅觉 —— 股力 ≥80 被收割概率再降两成（25% 保底仍在）
    if (holding && ctx.player->stockSkill() >= b.stockSkillInsider) failP *= 0.8;
    // R4：波动率状态机
    if (regimeBars_ <= 0) rollRegime();
    --regimeBars_;
    const double volMult = b.stockRegimeVol[static_cast<std::size_t>(regime_)] *
                           (breaker_ > 0 ? b.stockBreakerVolFactor : 1.0);
    if (breaker_ > 0) --breaker_;

    notice_.clear(); // 本根 K 线的系统提示从零开始（step 不再清理）

    // 一根 K 线：开盘 = 前收盘，内部再走若干子步形成高低价，收盘决定下一根开盘
    StockBar bar;
    bar.o = price_;
    bar.h = price_;
    bar.l = price_;
    double p = price_;
    for (int i = 0; i < b.stockIntraSteps; ++i) {
        double drift;
        if (holding) {
            // 大一学生是被收割对象：股力低时 K 线更倾向收阴
            drift = stockRng_.chance(failP)
                        ? -stockRng_.uniform(b.stockVolMin, b.stockVolMax)
                        : +stockRng_.uniform(b.stockVolMin, b.stockVolMax);
        } else {
            drift = (stockRng_.chance(0.5) ? 1.0 : -1.0) *
                    stockRng_.uniform(b.stockVolMin * 0.4, b.stockVolMax * 0.5);
        }
        drift *= volMult; // R4：状态机缩放波动
        p = std::clamp(p * (1.0 + drift), 0.5, 999.0);
        bar.h = std::max(bar.h, p);
        bar.l = std::min(bar.l, p);
    }
    if (stockRng_.chance(b.stockCrashProb)) { // 黑天鹅
        p = std::clamp(p * (1.0 - b.stockCrashDrop), 0.5, 999.0);
        bar.h = std::max(bar.h, p);
        bar.l = std::min(bar.l, p);
    }
    if (stockRng_.chance(b.stockBoomProb)) { // 天降横财
        p = std::clamp(p * (1.0 + b.stockBoomRise), 0.5, 999.0);
        bar.h = std::max(bar.h, p);
        bar.l = std::min(bar.l, p);
    }
    // R1：涨跌停板 —— 收盘/最高/最低都钳制在前收盘 ±10%
    const double hiLim = bar.o * (1.0 + b.stockPriceLimit);
    const double loLim = std::max(0.5, bar.o * (1.0 - b.stockPriceLimit));
    p = std::clamp(p, loLim, hiLim);
    bar.h = std::min(bar.h, hiLim);
    bar.l = std::max(bar.l, loLim);
    // R10：熔断 —— 单根涨跌幅超阈值 → 冷静期（随后几根 K 线波动减半）
    const double chg = p / bar.o - 1.0;
    if (std::fabs(chg) >= b.stockBreakerThreshold) {
        breaker_ = b.stockBreakerBars;
        notice_ += "【熔断】单根波动超 " +
                   std::to_string(static_cast<int>(b.stockBreakerThreshold * 100)) +
                   "%，进入冷静期（后续波动减半）！";
        if (holding) ctx.flags->set("circuit_survivor"); // R18 成就：经历熔断未爆仓
    }
    // R11：庄家动向播报（股力 ≥60 且持仓时偶尔播报）
    if (holding && ctx.player->stockSkill() >= b.stockIndicatorSkill2 &&
        stockRng_.chance(0.30)) {
        if (!notice_.empty()) notice_ += " ｜ ";
        notice_ += chg >= 0.04 ? "🕵 庄家动向：主力资金进场，跟庄要快跑得更快！"
                 : chg <= -0.04 ? "🕵 庄家动向：主力出货迹象，小心接盘！"
                                : "🕵 庄家动向：多空胶着，庄家在观望。";
    }
    if (holding) ++holdBars_;
    // F19.02  把本次计算出来的数值和记录交给 step。按行动与按日更新的入口各自决定什么时候生成数据。
    step(ctx, p, bar);
}

// R16：盘前跳空 —— 每个新交易日按概率跳空并播发快讯
// C09  玺  区分行动更新和跨日更新
// 模拟行情在规则允许的时间点更新。行动、日期和周结算对应不同责任，显示层只读取结果。
// 自测  对比不耗时操作与一次进货后的图表记录数。
void StockSystem::onNewDay(GameContext& ctx) {
    const BalanceDef& b = cfg_.balance();
    if (!stockRng_.chance(b.stockGapChance)) return;
    const double gap = stockRng_.uniform(-b.stockGapMax, b.stockGapMax);
    if (std::fabs(gap) < 0.003) return;
    double target = price_ * (1.0 + gap);
    const double hiLim = price_ * (1.0 + b.stockPriceLimit);
    const double loLim = std::max(0.5, price_ * (1.0 - b.stockPriceLimit));
    target = std::clamp(target, loLim, hiLim);
    notice_.clear();
    StockBar bar;
    bar.o = price_;
    bar.h = std::max(price_, target);
    bar.l = std::min(price_, target);
    bar.c = target;
    static const char* good[] = {
        "文旅节开幕，景区客流创新高",
        "浦江夜游项目获批，营收预期上调",
        "机构调研频次翻倍，评级上调",
        "周边地产回暖，带动文旅消费",
    };
    static const char* bad[] = {
        "台风预警，景区临时闭园",
        "周边施工扰民，口碑评分下滑",
        "淡季客流不及预期，营收承压",
        "大股东减持公告，市场情绪转弱",
    };
    notice_ = gap > 0 ? std::string("📰 盘前快讯（利好）：") + good[stockRng_.next() % 4]
                      : std::string("📰 盘前快讯（利空）：") + bad[stockRng_.next() % 4];
    step(ctx, target, bar);
}

void StockSystem::applyExternalShock(GameContext& ctx, double mult) {
    if (mult <= 0.0) mult = 0.1;
    double target = std::clamp(price_ * mult, 0.5, 999.0);
    notice_.clear();
    StockBar bar;
    bar.o = price_;
    bar.h = std::max(price_, target);
    bar.l = std::min(price_, target);
    bar.c = target;
    step(ctx, target, bar);
}

// R5：周分红除息 —— 持股时按概率派现（股价同步除息回落），返回派现金额
double StockSystem::maybeDividend(GameContext& ctx) {
    const BalanceDef& b = cfg_.balance();
    if (shares_ <= 0 || price_ <= 0.5 || !stockRng_.chance(b.stockDivChance)) return 0.0;
    const double rate = stockRng_.uniform(b.stockDivMin, b.stockDivMax);
    const double cash = std::floor(shares_ * price_ * rate); // 派现取整（元）
    if (cash <= 0) return 0.0;
    const double exPrice = std::max(0.5, price_ * (1.0 - rate)); // 除息：股价同步回落
    notice_.clear();
    StockBar bar;
    bar.o = price_; // 除息前价
    bar.h = price_;
    bar.l = exPrice;
    bar.c = exPrice;
    price_ = exPrice;
    step(ctx, exPrice, bar); // 除息缺口柱（内部可能触发爆仓检查）
    char buf[160];
    std::snprintf(buf, sizeof(buf), "【分红】每股派息 %.1f%%，派现 ¥%lld（股价同步除息回落）",
                  rate * 100, static_cast<long long>(cash));
    if (notice_.empty()) notice_ = buf;
    else notice_ += " ｜ " + std::string(buf);
    return cash;
}

void StockSystem::step(GameContext& ctx, double close, const StockBar& bar) {
    // F19.03  先把当前值保留两位小数，再用它校正记录中的收尾值和上下边界，防止图形超出自身范围。
    price_ = std::round(close * 100.0) / 100.0;
    StockBar fixed = bar;
    fixed.c = price_;
    // 把这条记录的最高值和当前值比较，保留较大的数并按两位小数处理。
    fixed.h = std::round(std::max(fixed.h, price_) * 100.0) / 100.0;
    // 最低值则取较小的数。
    fixed.l = std::round(std::min(fixed.l, price_) * 100.0) / 100.0;
    // R2：成交量 —— 与振幅/持仓状态/随机抖动挂钩
    const double oRef = std::max(fixed.o, 0.01);
    const double amp = std::fabs(fixed.c - fixed.o) / oRef;
    fixed.v = std::floor(4000.0 + amp * 90000.0 + (shares_ > 0 ? 3500.0 : 0.0) +
                         stockRng_.uniform(0.0, 6000.0));
    // 把整理好的新记录放到列表最后。
    // F19.04  追加到历史末尾，超过配置上限就移除最早的记录。图表只需读取保留下来的这一段。
    bars_.push_back(fixed);
    // 数一数列表里的记录，检查有没有超过配置规定的上限。
    if (bars_.size() > static_cast<std::size_t>(cfg_.balance().stockBarsKeep))
        // 如果超了，就删除列表中的第一条，也就是最早的那条。
        bars_.erase(bars_.begin());
    if (shares_ > 0 && equity() <= 0.0) liquidate(ctx); // 爆仓
    ctx.updateBankruptcyFlag();
}

void StockSystem::liquidate(GameContext& ctx) {
    int proceeds = static_cast<int>(std::llround(positionValue()));
    long long debt = loan_;
    ctx.player->wallet().add(proceeds);
    ctx.player->wallet().charge(static_cast<int>(debt)); // 可扣成负数 → 债务
    notice_ = "【爆仓】持仓净值 ≤ 0，强制平仓！回款 ¥" + std::to_string(proceeds) +
              "，偿还融资 ¥" + std::to_string(debt) +
              "（自有本金 ¥" + std::to_string(static_cast<long long>(std::llround(principal_))) +
              " 全部损失）";
    roundTrips_++; // 爆仓也算一个回合（惨败）
    losses_++;
    const long long loss = proceeds - debt - std::llround(principal_);
    realizedTotal_ += loss;
    ctx.player->addIncomeStock(loss);
    ctx.updateBankruptcyFlag();
    holdBars_ = 0;
    shares_ = 0;
    costBasis_ = 0.0;
    principal_ = 0.0;
    loan_ = 0;
}
StockBuyQuote StockSystem::quoteBuy(int yuan) const {
    StockBuyQuote q;
    if (yuan <= 0 || !(price_ > 0)) return q;
    const double quantity = std::floor(static_cast<double>(yuan) * leverage() / price_ + 1e-10);
    const auto& b = cfg_.balance();
    const int limit = std::numeric_limits<int>::max();
    if (quantity > limit - shares_ || (quantity + shares_) * price_ > limit) {
        q.tooLarge = true;
        return q;
    }
    q.shares = static_cast<int>(quantity);
    if (q.shares == 0) return q;
    q.value = static_cast<int>(std::llround(q.shares * price_));
    q.commission = std::max(b.stockMinFee, static_cast<int>(std::llround(q.value * b.stockCommissionRate)));
    const int own = std::min(q.value, yuan);
    if (own > limit - q.commission) { q.tooLarge = true; return q; }
    q.cash = own + q.commission;
    q.loan = q.value - own;
    return q;
}

int StockSystem::maxBuyBudget(int cash) const {
    int lo = 0, hi = std::max(0, cash);
    while (lo < hi) {
        const int mid = lo + static_cast<int>((static_cast<long long>(hi) - lo + 1) / 2);
        const auto q = quoteBuy(mid);
        if (!q.tooLarge && q.cash <= cash) lo = mid;
        else hi = mid - 1;
    }
    return quoteBuy(lo).shares > 0 ? lo : 0;
}

StockSaleQuote StockSystem::quoteSale(int shares, double price) const {
    if (shares <= 0) return {};
    const auto& b = cfg_.balance();
    const double gross = shares * price;
    StockSaleQuote q;
    q.commission = std::max<long long>(b.stockMinFee, std::llround(gross * b.stockCommissionRate));
    q.stamp = std::max<long long>(b.stockMinFee, std::llround(gross * b.stockStampTax));
    q.proceeds = std::max(0LL, std::llround(gross) - q.commission - q.stamp);
    return q;
}

// C10  玺  让多个入口共享模拟状态
// 把状态查询、界面显示和存档读写分开。恢复后读取历史记录继续显示，避免重复执行已结算动作。
// 自测  保存并重新读取后比较时钟、历史长度和界面数值。
TradeResult StockSystem::buy(GameContext& ctx, int yuan) {
    // F20.02  先取得一份试算结果 q。接下来的分支用它检查输入和所需现金，此时尚未写入持仓。
    const auto q = quoteBuy(yuan);
    if (yuan <= 0) return {false, "请输入正整数金额。", 0};
    if (q.tooLarge) return {false, "订单金额超过单笔上限。", 0};
    if (!q.shares) return {false, "金额不足一股。现价 ¥" + fmtPrice(price_), 0};
    if (!ctx.player->wallet().canAfford(q.cash))
        return {false, "现金不足。本单共需 ¥" + std::to_string(q.cash) +
                       "，含佣金 ¥" + std::to_string(q.commission) + "。", 0};
    const int stamina = cfg_.balance().staminaStockCost;
    // F20.03  现金检查通过后才尝试扣体力。失败时提前返回，钱包和持有数量不会被本次请求改动。
    if (!ctx.player->energy().spend(stamina))
        return {false, "体力不足。交易需要 " + std::to_string(stamina) + " 点体力。", 0};

    const int sharesNew = q.shares, cost = q.value, borrowed = q.loan;
    const int fee = q.commission, outlay = q.cash - fee, lev = leverage();
    // F20.04  通过校验后才记账。实付、借款、成本和份数是不同字段，更新后再检查本局状态。
    ctx.player->wallet().spend(q.cash);
    if (lev >= 2) ctx.flags->set("lever_used");
    ctx.flags->set("stock_traded");
    loan_ += borrowed;
    costBasis_ += cost;
    principal_ += outlay + fee; // 自有本金：实付现金 + 买入佣金
    shares_ += sharesNew;
    totalFees_ += fee; // R6：交易账本
    ctx.updateBankruptcyFlag();
    return {true, "买入 SHU x" + std::to_string(sharesNew) + "（杠杆 x" + std::to_string(lev) +
                      "）实付 ¥" + std::to_string(outlay + fee) +
                      "（含佣金 ¥" + std::to_string(fee) + "）" +
                      (borrowed > 0 ? "，融资 ¥" + std::to_string(borrowed) : ""), outlay};
}

TradeResult StockSystem::sellAll(GameContext& ctx) {
    if (shares_ <= 0) return {false, "空仓，没什么可卖的", 0};
    const BalanceDef& b = cfg_.balance();
    if (!ctx.player->energy().spend(b.staminaStockCost))
        return {false, "体力不支…（需要 " + std::to_string(b.staminaStockCost) + " 点体力）", 0};

    // F20.06  先留下原有份数再计算结果。后面会把数量归零，提早保存才能在反馈里说明本次处理了多少份。
    int heldShares = shares_;
    const auto sale = quoteSale(heldShares, price_);
    const int fee = static_cast<int>(sale.commission + sale.stamp);
    const int proceeds = static_cast<int>(sale.proceeds);
    long long debt = loan_;
    long long principal = static_cast<long long>(std::llround(principal_));

    ctx.player->wallet().add(proceeds);
    if (debt > 0) ctx.player->wallet().charge(static_cast<int>(debt));
    long long net = static_cast<long long>(proceeds) - debt;
    long long pnl = net - principal; // 对自有资金的实现盈亏（含两笔手续费/利息）

    // R6：交易统计账本
    // F20.07  先更新完成次数、累计结果和费用统计，再清空属于这一笔持仓的字段。历史统计要跨多次操作保留。
    roundTrips_++;
    if (pnl >= 0) wins_++; else losses_++;
    realizedTotal_ += pnl;
    ctx.player->addIncomeStock(pnl); // R10：股票已实现盈亏
    totalFees_ += fee;
    holdBars_ = 0;
    // R18 成就：单回合收益率 ≥50% 落袋（钻石手）
    if (principal > 0 && static_cast<double>(pnl) / static_cast<double>(principal) >= 0.5)
        ctx.flags->set("diamond_hands");

    // F20.08  数量、成本、本金和借款一起清零。若只清数量，下一次操作就会错误继承旧记录。
    shares_ = 0;
    costBasis_ = 0.0;
    principal_ = 0.0;
    loan_ = 0;
    ctx.updateBankruptcyFlag();

    std::string msg = "清仓 SHU x" + std::to_string(heldShares) + "，回款 ¥" +
                      std::to_string(proceeds) +
                      (debt > 0 ? "，偿还融资 ¥" + std::to_string(debt) : "") +
                      "，净入 ¥" + std::to_string(net);
    if (pnl >= 0) msg += "（盈利 ¥" + std::to_string(pnl) + "）";
    else msg += "（亏损 ¥" + std::to_string(-pnl) + "）";
    msg += "｜佣金+印花税 ¥" + std::to_string(fee);
    return {true, msg, proceeds};
}

// 鼠标和键盘都能请求切到下一项。到底能不能切换，还得由同一个对象检查。
TradeResult StockSystem::cycleLeverage() {
    // 配置加载时保证列表非空。取余让末项的下一步回到第 0 项。
    const auto& options = leverageOptions();
    const auto next = (leverageIndex_ + 1) % options.size();
    return setLeverage(options[next]);  // 是否允许切换仍由同一条规则判断
}

TradeResult StockSystem::setLeverage(int lev) {
    const auto& opts = cfg_.balance().stockLeverages;
    auto it = std::find(opts.begin(), opts.end(), lev);
    if (it == opts.end()) return {false, "不支持的杠杆倍数", 0};
    if (shares_ > 0) return {false, "有持仓不能改杠杆，先清仓", 0};
    leverageIndex_ = static_cast<int>(it - opts.begin());
    return {true, "杠杆切换为 x" + std::to_string(lev) + "（融资炒股，爆仓自负）", 0};
}

// R9：杠杆分级利息 —— 杠杆越高融资越贵
long long StockSystem::weeklyInterest(long long debt) const {
    if (debt <= 0) return 0;
    const BalanceDef& b = cfg_.balance();
    const int lev = leverage();
    double rate = b.stockLoanWeeklyRate;
    if (lev >= 5) rate = b.stockLoanRateX5;
    else if (lev >= 2) rate = b.stockLoanRateX2;
    return std::max(1LL, std::llround(debt * rate));
}

long long StockSystem::chargeWeeklyInterest() {
    const auto interest = weeklyInterest(loan_);
    loan_ += interest;
    return interest;
}

Json StockSystem::toJson() const {
    // 保存时，先准备一个空列表。
    Json bars = Json::array();
    // 逐条取出画图用的记录。
    for (const auto& b : bars_)
        // 依次保存每条记录里的数字。
        bars.push_back(Json{{"o", b.o}, {"h", b.h}, {"l", b.l}, {"c", b.c}, {"v", b.v}});
    return Json{
        {"price", price_},
        {"bars", bars},
        {"shares", shares_},
        {"costBasis", costBasis_},
        {"principal", principal_},
        {"loan", loan_},
        {"leverageIndex", leverageIndex_},
        {"regime", regime_},
        {"regimeBars", regimeBars_},
        {"breaker", breaker_},
        {"holdBars", holdBars_},
        {"roundTrips", roundTrips_},
        {"wins", wins_},
        {"losses", losses_},
        {"totalFees", totalFees_},
        {"realizedTotal", realizedTotal_},
        {"rng", stockRng_.toJson()}, // 行情独立随机流状态随存档走
    };
}

void StockSystem::fromJson(const Json& j) {
    price_ = ju::getOr(j, "price", price_);
    // 读回时先清空当前列表，避免留下上一次的记录。
    bars_.clear();
    if (j.contains("bars") && j["bars"].is_array()) {
        // 再从存档逐条取出数据。
        for (const auto& e : j["bars"]) {
            StockBar b;
            // 这里读的是开始值。找不到它时，使用当前数值。
            b.o = ju::getOr(e, "o", price_);
            b.h = ju::getOr(e, "h", price_);
            b.l = ju::getOr(e, "l", price_);
            b.c = ju::getOr(e, "c", price_);
            b.v = ju::getOr(e, "v", 0.0); // 旧档无成交量 → 0（图表跳过）
            if (!bars_.empty()) b.o = bars_.back().c; // 开盘衔接前一根收盘
            bars_.push_back(b);
        }
    } else if (j.contains("history") && j["history"].is_array()) {
        // 旧版存档（纯收盘价序列）→ 合成为平底 K 线，兼容读档
        for (const auto& p : j["history"]) {
            StockBar b;
            double c = p.get<double>();
            b.o = bars_.empty() ? c : bars_.back().c;
            b.h = std::max(b.o, c);
            b.l = std::min(b.o, c);
            b.c = c;
            bars_.push_back(b);
        }
    }
    if (bars_.empty()) {
        StockBar b;
        b.o = b.h = b.l = b.c = price_;
        bars_.push_back(b);
    }
    price_ = bars_.back().c;
    shares_ = ju::getOr(j, "shares", shares_);
    costBasis_ = ju::getOr(j, "costBasis", costBasis_);
    principal_ = ju::getOr(j, "principal", principal_);
    loan_ = ju::getOr(j, "loan", loan_);
    leverageIndex_ = ju::getOr(j, "leverageIndex", leverageIndex_);
    regime_ = ju::getOr(j, "regime", regime_);
    regimeBars_ = ju::getOr(j, "regimeBars", regimeBars_);
    breaker_ = ju::getOr(j, "breaker", breaker_);
    holdBars_ = ju::getOr(j, "holdBars", holdBars_);
    roundTrips_ = ju::getOr(j, "roundTrips", roundTrips_);
    wins_ = ju::getOr(j, "wins", wins_);
    losses_ = ju::getOr(j, "losses", losses_);
    totalFees_ = ju::getOr(j, "totalFees", totalFees_);
    realizedTotal_ = ju::getOr(j, "realizedTotal", realizedTotal_);
    if (leverageIndex_ < 0 ||
        leverageIndex_ >= static_cast<int>(cfg_.balance().stockLeverages.size()))
        leverageIndex_ = 0;
    if (regime_ < 0 || regime_ > 2) regime_ = 1;
    if (shares_ < 0) shares_ = 0;
    if (loan_ < 0) loan_ = 0;
    if (costBasis_ < 0) costBasis_ = 0.0;
    if (principal_ < 0) principal_ = 0.0;
    if (j.contains("rng")) stockRng_.fromJson(j["rng"]);
}
