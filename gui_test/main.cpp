// ============================================================
// 《黄埔江上又一人》· 最简 SFML 图形界面（图形化控制台）
// ------------------------------------------------------------
// 设计目标（和课程任务一一对应）：
//   1. 不改游戏规则：core/player/economy/events/stock/save 一行不动；
//   2. 不改操作方式：仍然输入 1 / 2 / 3、b 4 20、q 这类命令；
//   3. 不改页面层级：标题→校园→移动/市场/背包/炒股/事件/周报/结局；
//   4. 只多做一个窗口：把控制台里同样的文字页面画到 SFML 窗口里；
//   5. 默认状态：启动停在标题页，seed=20260901，data/ 数值原样。
//
// 编译：见同目录 CMakeLists.txt / build.bat
// 运行：huangpu_gui_sfml.exe [--data 目录] [--seed N]
// 测试：huangpu_gui_sfml.exe --frames 30   （跑 30 帧后截图退出，不影响默认启动）
// ============================================================

#include <SFML/Graphics.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "actions/Commands.h"
#include "core/ConfigManager.h"
#include "core/DomainEvents.h"
#include "core/EventBus.h"
#include "core/GameContext.h"
#include "core/IEffect.h"
#include "core/Random.h"
#include "core/ScreenManager.h"
#include "core/Session.h"
#include "core/WeekSettlement.h"
#include "economy/Market.h"
#include "events/EndingJudge.h"
#include "events/EventScheduler.h"
#include "events/GameEvent.h"
#include "player/Inventory.h"
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "save/SaveManager.h"
#include "stock/StockSystem.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"
#include "util/Json.h"
#include "util/StringUtils.h"

namespace {

// ---------- 颜色（统一放这里，改配色只改这一处） ----------
constexpr sf::Vector2u kCanvasSize{1280, 720};
const sf::Color kBg(18, 20, 26);
const sf::Color kBar(32, 36, 46);
const sf::Color kLine(64, 70, 86);
const sf::Color kText(225, 230, 238);
const sf::Color kDim(130, 138, 155);
const sf::Color kAccent(255, 210, 130);
const sf::Color kCyan(120, 200, 220);
const sf::Color kGood(120, 220, 160);
const sf::Color kBad(240, 110, 110);
const sf::Color kMagenta(210, 150, 220);

// SFML 3 的 sf::String(std::string) 按“本地编码”（中文 Windows 是 GBK）解释，
// 而源码里的中文是 UTF-8，所以统一走 fromUtf8，否则窗口里全是乱码。
// 另外：SimHei 没有 U+00A5(¥) 的字形，会画成 □；这里统一换成全角 ￥(U+FFE5)。
// 游戏逻辑里的金额文案（周报、交易提示）用的是 ¥，所以这个替换必须在绘制入口做。
sf::String u8(const std::string& raw) {
    const std::string yen = "\xC2\xA5";     // UTF-8: ¥
    const std::string full = "\xEF\xBF\xA5"; // UTF-8: ￥
    std::string s = raw;
    std::size_t pos = 0;
    while ((pos = s.find(yen, pos)) != std::string::npos) {
        s.replace(pos, yen.size(), full);
        pos += full.size();
    }
    return sf::String::fromUtf8(s.begin(), s.end());
}

std::string money(long long v) { return "￥" + std::to_string(v); }
std::string money(int v) { return money(static_cast<long long>(v)); }
std::string money(double v) { return money(static_cast<long long>(v)); }

std::string fmt2(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}

// 一个页面的一行文字。rule=true 表示“画一条横线”，不画文字。
struct Line {
    std::string text;
    sf::Color color = kText;
    bool rule = false;
};

Line L(std::string s, sf::Color c = kText) { return {std::move(s), c, false}; }
Line R() { return {"", kLine, true}; }

} // namespace

class GuiApp;

// ============================================================
// GuiScreen：所有页面的基类
// 它实现原项目的 IScreen 接口，所以可以直接放进 ScreenManager：
//   render()             -> 画这一页
//   handleInput(string)  -> 处理一行命令
// 子类只管“这一页显示什么文字、收到命令做什么”，不碰绘图细节。
// ============================================================
class GuiScreen : public IScreen {
public:
    explicit GuiScreen(GuiApp& app) : app_(app) {}

    void render() override; // 定义放在 GuiApp 后面（需要完整类型）
    bool isModal() const override { return modal_; }

    // 鼠标点击：lineText=被点中的那一行文字，localX=相对正文左边距的 x。
    // 默认返回 false（这一页不接受点击）；子类只提供“标记 -> 原命令”的映射。
    bool handleClick(const std::string& lineText, float localX);

protected:
    virtual std::string title() const = 0;
    virtual std::vector<Line> body() const = 0;
    virtual std::string hint() const { return "输入命令后按 Enter"; }
    virtual unsigned fontSize() const { return 19; }
    virtual float lineHeight() const { return 26.f; }

    // 点击整行/整页都等价于输入某个命令的页面：返回 true 表示已处理
    virtual bool clickAnywhere() const { return false; }
    // 行内可点标记，例如 {"[1]", "1"}, {"[2]", "2"}
    virtual std::vector<std::pair<std::string, std::string>> clickItems() const { return {}; }

    // 按“标记文字”在行内的实际像素位置，判断点中了哪一项
    std::string clickByMarkers(const std::string& lineText, float localX,
                               const std::vector<std::pair<std::string, std::string>>& items);

    GuiApp& app_;
    bool modal_ = false;
};

// ============================================================
// GuiApp：窗口 + 流程
// 它负责三件事：
//   1. 持有 SFML 窗口、字体、输入行；
//   2. 复制原 Game 的“新局/行动/结算/弹窗/结局”流程；
//   3. 把当前屏幕画出来。
// 注意：这里不是重写规则，只是把 Game::run() 的“读一行 -> 交给屏幕”
// 换成“读一个 SFML 事件 -> 交给屏幕”。
// ============================================================
class GuiApp {
public:
    GuiApp(const std::string& dataDir, const std::string& saveDir, std::uint64_t seed);
    void run();

    // ---- 屏幕层要用的公开接口（与 Game 的公开方法一一对应） ----
    GameContext* ctx() { return ctx_.get(); }
    ConfigManager& config() { return config_; }
    ScreenManager& screens() { return screens_; }
    SaveManager& saves() { return saves_; }
    const WeekSettlement::Report& lastReport() const { return lastReport_; }
    const EndingDef* chosenEnding() const { return chosenEnding_; }

    void newGame();
    bool loadGame(int slot, std::string& err);
    bool saveGame(int slot, std::string& err);
    void performAction(std::unique_ptr<ICommand> cmd);
    void checkBankruptcy();
    void checkAchievements();
    void finishAction(const ActionOutcome& out);
    void finishWeekNow();
    void requestEndWeek();
    void backToTitle();
    void exitApp() { running_ = false; }

    // ---- 绘制入口：GuiScreen::render() 调它 ----
    void drawPage(const std::string& title,
                  const std::vector<Line>& body,
                  const std::string& hint,
                  unsigned fontSize,
                  float lineHeight);

    // 量一段文字在窗口里的像素宽度（点击命中用，不绘制）
    float textWidth(const std::string& s, unsigned size);
    const std::string& input() const { return input_; }

    unsigned autoFrames = 0; // 仅测试用：>0 时跑 N 帧截图退出

private:
    void handleEvents();
    void updateView(sf::Vector2u size);
    void handleClick(sf::Vector2i pixel);
    void submit();
    void resolveFlow();
    void queueEventDialog(const GameEvent* ev);
    void queueWeeklyReport();

    void drawString(const sf::String& s, float x, float y, unsigned size, sf::Color color);
    void drawText(const std::string& s, float x, float y, unsigned size, sf::Color color);
    float drawWrapped(const std::string& text, float x, float y, float maxWidth,
                      sf::Color color, unsigned size, float lineHeight);
    float drawParagraph(const std::string& text, float x, float y, float maxWidth,
                        sf::Color color, unsigned size, float lineHeight);
    void drawRule(float y);
    void drawLogo();
    void screenshot();

    sf::RenderWindow window_;
    sf::View view_{sf::FloatRect({0.f, 0.f}, sf::Vector2f(kCanvasSize))};
    sf::Font font_;
    sf::Texture logoTexture_;
    bool hasLogo_ = false;
    ConfigManager config_;
    Random rng_;
    EventBus bus_;
    SaveManager saves_;
    ScreenManager screens_;

    std::unique_ptr<GameContext> ctx_;
    std::deque<std::unique_ptr<IScreen>> pendingDialogs_;
    WeekSettlement::Report lastReport_;
    const EndingDef* chosenEnding_ = nullptr;

    bool endingPending_ = false;
    bool running_ = true;
    bool screenshotRequested_ = false;
    std::string input_;

    // 上一帧画出的正文行位置，用于把鼠标坐标换算成“点中了哪一行”
    struct ClickLine {
        std::string text;
        float top = 0.f;
        float bottom = 0.f;
    };
    std::vector<ClickLine> clickLines_;
};

// ============================================================
// 各个页面（按“叶子页面 -> 校园 -> 标题”的顺序定义，避免前向引用）
// ============================================================

// ---------------- 玩法说明 ----------------
class HelpScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "help"; }

protected:
    bool clickAnywhere() const override { return true; }
    std::string title() const override { return "玩法说明"; }

    std::vector<Line> body() const override {
        return {
            L("· 一学期 16 个教学周 + 第 17、18 周考试周（共 18 周），每天按 24 小时制推进，周日结算。"),
            L("· 移动、打工、学习和社交各有耗时与体力成本。商品成交也会推进时间。"),
            L("· 炒股：手机随时买卖「浦江文旅（SHU）」，耗体力，时钟保持原值。持仓前可选择杠杆。"),
            L("  清仓回款会扣除费用并偿还融资。游戏以当前持仓和设置判定风险。"),
            L("· 低买高卖赚差价：留意地点系数、每周趋势和需求高峰（期中第 8 周、考试季 15~18 周）。"),
            L("· 考试周学习有冲刺加成（图书馆 +9 分），教材/咖啡/打印额度价格飞涨。"),
            L("· 每周生活费自动扣除；期末结局由总资产、学业与人物关系等条件决定。"),
            L("· 社交线：社交页可查看下次邀约。帮陈默整理资料、帮罗露西核票可解锁交易加成。"),
            L("· 情报来自室友，每周一条，80% 准确 —— 剩下的 20% 就是人生。"),
            L(""),
            L("[任意键] 返回"),
        };
    }

    std::string hint() const override { return "按 Enter 返回"; }

    void handleInput(const std::string&) override { app_.screens().pop(); }
};

// ---------------- 存读档 ----------------
class SaveLoadScreen : public GuiScreen {
public:
    SaveLoadScreen(GuiApp& app, bool saveMode) : GuiScreen(app), saveMode_(saveMode) {
        modal_ = true;
    }
    const char* id() const override { return "saveload"; }

protected:
    std::vector<std::pair<std::string, std::string>> clickItems() const override {
        return {{"[0]", "0"}, {"[1]", "1"}, {"[2]", "2"}, {"[3]", "3"}, {"[4]", "4"}, {"[5]", "5"}, {"[q]", "q"}};
    }
    std::string title() const override { return saveMode_ ? "保存进度" : "读取进度"; }

    std::vector<Line> body() const override {
        std::vector<Line> out;
        for (const auto& s : app_.saves().listSlots()) {
            std::string label = s.slot == SaveManager::kAutoSlot
                                    ? "自动档"
                                    : "槽位 " + std::to_string(s.slot);
            out.push_back(L("[" + std::to_string(s.slot) + "] " + strutil::padRight(label, 10) +
                                (s.exists ? s.summary : "（空）"),
                            s.exists ? kGood : kDim));
        }
        out.push_back(R());
        if (!feedback_.empty()) out.push_back(L(feedback_, kCyan));
        out.push_back(L("[0-5] 选择槽位    [q] 返回"));
        return out;
    }

    std::string hint() const override { return "输入 0-5 选择槽位，q 返回"; }

    void handleInput(const std::string& in) override {
        std::string cmd = strutil::toLower(in);
        if (cmd == "q") {
            app_.screens().pop();
            return;
        }
        if (cmd.size() != 1 || cmd[0] < '0' || cmd[0] > '5') return;
        int slot = cmd[0] - '0';
        std::string err;
        if (saveMode_) {
            if (slot == SaveManager::kAutoSlot) {
                feedback_ = "自动档由周结算写入，请选择手动槽。";
                return;
            }
            feedback_ = app_.saveGame(slot, err)
                            ? "已保存到槽位 " + std::to_string(slot)
                            : "保存失败: " + err;
        } else {
            if (app_.loadGame(slot, err)) return; // 读档成功：屏幕栈已重置
            feedback_ = "读档失败: " + err;
        }
    }

private:
    bool saveMode_;
    std::string feedback_;
};

// ---------------- 背包 ----------------
class InventoryScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "inventory"; }

protected:
    bool clickAnywhere() const override { return true; }
    std::string title() const override {
        GameContext* c = app_.ctx();
        if (!c) return "背包";
        return "背包 · " + std::to_string(c->player->inventory().usedSlots()) + "/" +
               std::to_string(c->player->inventory().capacity()) + " 格";
    }

    std::vector<Line> body() const override {
        GameContext* c = app_.ctx();
        if (!c) return {};
        std::vector<Line> out;
        if (c->player->inventory().empty()) {
            out.push_back(L("背包空空如也。"));
        } else {
            out.push_back(L(strutil::padRight("商品", 14) + strutil::padRight("数量", 6) +
                            strutil::padRight("均价", 8) + strutil::padRight("本地卖价", 9) +
                            "浮动盈亏"));
            out.push_back(R());
            for (const auto& item : c->player->inventory().items()) {
                const GoodsDef* g = c->config.goods(item.goodsId);
                if (!g) continue;
                int sellHere = c->market->sellPrice(c->locationId, item.goodsId);
                long long diff = static_cast<long long>(sellHere) * item.qty -
                                 static_cast<long long>(item.avgCost) * item.qty;
                std::string diffStr = (diff >= 0 ? "+" : "") + std::to_string(diff);
                out.push_back(L(strutil::padRight(g->name, 14) +
                                    strutil::padRight("x" + std::to_string(item.qty), 6) +
                                    strutil::padRight(std::to_string(static_cast<int>(item.avgCost)), 8) +
                                    strutil::padRight(std::to_string(sellHere), 9) + diffStr,
                                diff >= 0 ? kGood : kBad));
            }
        }
        out.push_back(R());
        out.push_back(L("[q] 返回（卖出请在市场界面操作）"));
        return out;
    }

    std::string hint() const override { return "按 Enter 返回"; }

    void handleInput(const std::string&) override { app_.screens().pop(); } // 任意键返回
};

// ---------------- 市场 ----------------
class MarketScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "market"; }

protected:
    std::string title() const override {
        GameContext* c = app_.ctx();
        if (!c) return "市场";
        const LocationDef* loc = c->config.location(c->locationId);
        return "市场 · " + (loc ? loc->name : c->locationId) + " · 现金 " +
               money(c->player->wallet().get());
    }

    std::vector<Line> body() const override {
        GameContext* c = app_.ctx();
        if (!c) return {};
        std::vector<Line> out;
        out.push_back(L(strutil::padRight("序号", 6) + strutil::padRight("商品", 14) +
                        strutil::padRight("买价", 7) + strutil::padRight("卖价", 7) +
                        strutil::padRight("持有", 6) + strutil::padRight("可买", 7) + strutil::padRight("库存", 7) + "趋势"));
        out.push_back(R());

        auto listings = c->market->listAt(c->locationId);
        int i = 1;
        for (const auto& li : listings) {
            std::string buy = li.canBuy ? std::to_string(li.buyPrice) : "—";
            std::string arrow = c->market->trendArrow(c->locationId, li.goods->id);
            sf::Color col = kText;
            if (arrow == "▲") col = kBad;       // A 股习惯：红涨绿跌
            else if (arrow == "▼") col = kGood;

            int owned = 0;
            if (const Inventory::Item* item = c->player->inventory().find(li.goods->id))
                owned = item->qty;

            out.push_back(L(strutil::padRight("[" + std::to_string(i) + "]", 6) +
                                strutil::padRight(li.goods->name, 14) + strutil::padRight(buy, 7) +
                                strutil::padRight(std::to_string(li.sellPrice), 7) +
                                strutil::padRight(std::to_string(owned), 6) +
                                strutil::padRight(li.canBuy ? std::to_string(li.quotaLeft) : "—", 7) +
                                strutil::padRight(li.canBuy ? std::to_string(li.stockLeft) : "—", 7) +
                                arrow,
                            col));
            ++i;
        }
        out.push_back(R());
        out.push_back(L(feedback_, kCyan));
        out.push_back(L("b <序号> [数量|max] 买入    s <序号> [数量|max] 卖出    q 返回（限购每日重置，库存逐日补充）"));
        return out;
    }

    std::string hint() const override { return "例：b 4 20 买入 20 件；s 4 max 全卖；q 返回"; }
    unsigned fontSize() const override { return 18; }

    void handleInput(const std::string& in) override {
        GameContext* c = app_.ctx();
        if (!c) return;
        std::string cmd = strutil::toLower(in);
        if (cmd == "q" || cmd.empty()) {
            app_.screens().pop();
            return;
        }
        auto tokens = strutil::split(cmd);
        if (tokens.size() < 2) {
            feedback_ = "输入格式：b <序号> [数量|max] 或 s <序号> [数量|max]";
            return;
        }
        bool isBuy = tokens[0] == "b";
        bool isSell = tokens[0] == "s";
        if (!isBuy && !isSell) {
            feedback_ = "未知命令：" + tokens[0];
            return;
        }
        int idx = -1;
        try {
            idx = std::stoi(tokens[1]);
        } catch (...) {
            feedback_ = "序号要是数字";
            return;
        }
        auto listings = c->market->listAt(c->locationId);
        if (idx < 1 || idx > static_cast<int>(listings.size())) {
            feedback_ = "没有这个序号";
            return;
        }
        const Market::Listing& li = listings[static_cast<std::size_t>(idx - 1)];
        const std::string& goodsId = li.goods->id;

        int qty = 1;
        if (tokens.size() >= 3) {
            if (tokens[2] == "max") {
                if (isBuy) {
                    qty = c->trade->maxBuyQuantity(*c, goodsId);
                } else {
                    const Inventory::Item* item = c->player->inventory().find(goodsId);
                    qty = item ? item->qty : 0;
                }
            } else {
                try {
                    qty = std::stoi(tokens[2]);
                } catch (...) {
                    feedback_ = "数量要是数字或 max";
                    return;
                }
            }
        }
        TradeResult r = isBuy ? c->trade->buy(*c, goodsId, qty) : c->trade->sell(*c, goodsId, qty);
        feedback_ = r.msg;
        ActionOutcome out;
        out.result.ok = r.ok;
        out.weekAdvanced = c->handleFaintAndAdvance(feedback_);
        app_.finishAction(out);
    }

private:
    std::string feedback_ = "买低卖高，限购每日重置，库存逐日补充。成交后推进游戏时间。";
};

// ---------------- 移动 ----------------
class TravelScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "travel"; }

protected:
    std::vector<std::pair<std::string, std::string>> clickItems() const override {
        return {{"[1]", "1"}, {"[2]", "2"}, {"[3]", "3"},
                {"[4]", "4"}, {"[5]", "5"}, {"[6]", "6"}, {"[q]", "q"}};
    }
    std::string title() const override { return "去哪儿？（移动耗时和体力）"; }

    std::vector<Line> body() const override {
        GameContext* c = app_.ctx();
        if (!c) return {};
        std::vector<Line> out;
        int i = 1;
        for (const auto& l : c->config.locations()) {
            std::string prefix = l.id == c->locationId ? "→" : " ";
            out.push_back(L(prefix + " [" + std::to_string(i) + "] " + strutil::padRight(l.name, 16) +
                            "  " + l.desc,
                            l.id == c->locationId ? kAccent : kText));
            ++i;
        }
        out.push_back(R());
        out.push_back(L("输入编号移动，[q] 返回"));
        return out;
    }

    std::string hint() const override { return "输入 1-6 选择地点，q 返回"; }

    void handleInput(const std::string& in) override {
        std::string cmd = strutil::toLower(in);
        GameContext* c = app_.ctx();
        if (!c) return;
        if (cmd == "q") {
            app_.screens().pop();
            return;
        }
        int idx = -1;
        try {
            idx = std::stoi(cmd);
        } catch (...) {
            return;
        }
        const auto& locs = c->config.locations();
        if (idx >= 1 && idx <= static_cast<int>(locs.size())) {
            app_.performAction(std::make_unique<MoveCommand>(locs[static_cast<std::size_t>(idx - 1)].id));
            app_.screens().pop();
        }
    }
};

// ---------------- 炒股页的小工具（K 线文本图） ----------------
namespace {

constexpr int kChartRows = 12; // K 线图行数
constexpr int kChartBars = 18; // 可见 K 线条数

// 把 StockBar 画成“字符蜡烛图”。返回 12 行字符串，直接当页面文字画。
std::vector<std::string> candleLines(const std::vector<StockBar>& bars, double lastPrice) {
    std::vector<std::string> out;
    if (bars.empty()) {
        out.push_back("（暂无行情）");
        return out;
    }
    std::size_t start = bars.size() > static_cast<std::size_t>(kChartBars)
                            ? bars.size() - static_cast<std::size_t>(kChartBars)
                            : 0;
    double lo = bars[start].l, hi = bars[start].h;
    for (std::size_t i = start; i < bars.size(); ++i) {
        lo = std::min(lo, bars[i].l);
        hi = std::max(hi, bars[i].h);
    }
    if (hi - lo < 1e-9) hi = lo + 1.0;
    double rowSpan = (hi - lo) / kChartRows;
    for (int r = 0; r < kChartRows; ++r) {
        double pTop = hi - (hi - lo) * r / kChartRows;
        double pBot = hi - (hi - lo) * (r + 1) / kChartRows;
        std::string rowStr;
        for (std::size_t i = start; i < bars.size(); ++i) {
            const StockBar& b = bars[i];
            double bodyLo = std::min(b.o, b.c), bodyHi = std::max(b.o, b.c);
            bool bodyHit;
            if (bodyHi - bodyLo >= rowSpan) bodyHit = bodyLo < pTop && bodyHi > pBot;
            else bodyHit = (bodyLo + bodyHi) / 2 >= pBot && (bodyLo + bodyHi) / 2 < pTop;
            bool wickHit = (b.l < pTop && b.h > pBot) && !bodyHit;
            if (bodyHit) rowStr += "███";
            else if (wickHit) rowStr += " │ ";
            else rowStr += "   ";
            rowStr += " ";
        }
        if (lastPrice >= pBot && lastPrice <= pTop)
            rowStr += "← 现价 ￥" + fmt2(lastPrice);
        out.push_back(rowStr);
    }
    return out;
}

} // namespace

// ---------------- 炒股 ----------------
class StockScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "stock"; }

protected:
    std::vector<std::pair<std::string, std::string>> clickItems() const override {
        return {{"[1:", "1"}, {"[2:", "2"}, {"[3:", "3"}, {"[4:", "4"},
                {"[5:", "5"}, {"[6:", "6"}, {"[q:", "q"}};
    }
    std::string title() const override {
        GameContext* c = app_.ctx();
        if (!c) return "炒股";
        return "浦江文旅（SHU）· 炒股 · 股力 " + std::to_string(c->player->stockSkill()) + "/" +
               std::to_string(c->config.balance().stockSkillMax) + " · 体力 " +
               std::to_string(c->player->energy().get()) + "/" +
               std::to_string(c->player->energy().max());
    }

    std::vector<Line> body() const override {
        GameContext* c = app_.ctx();
        if (!c) return {};
        const StockSystem* s = c->stock.get();
        std::vector<Line> out;

        const auto& bars = s->bars();
        double prev = bars.size() >= 2 ? bars[bars.size() - 2].c : s->price();
        double pct = prev > 1e-9 ? (s->price() - prev) / prev * 100.0 : 0.0;
        char pctBuf[32];
        std::snprintf(pctBuf, sizeof(pctBuf), "%+.2f%%", pct);
        out.push_back(L(std::string("现价 ￥") + fmt2(s->price()) + "  " + pctBuf +
                            " ｜ 持仓时收阴概率 " +
                            std::to_string(static_cast<int>(std::round(s->effectiveFailProb(*c) * 100))) +
                            "%（股力越高越倾向赚钱，但永不保证）",
                        pct >= 0 ? kBad : kGood));

        if (bars.size() <= 1) {
            out.push_back(L("（行情还没开始：去行动，K 线才会长出来）", kDim));
        } else {
            for (const auto& line : candleLines(bars, s->price())) out.push_back(L(line, kDim));
        }
        out.push_back(R());
        if (!s->notice().empty()) out.push_back(L(s->notice(), kBad));
        out.push_back(L("持仓 " + std::to_string(s->shares()) + " 股（成本 ￥" + fmt2(s->avgCost()) +
                        "/股） ｜ 市值 " + money(s->positionValue()) + " ｜ 浮动盈亏 " +
                        (s->unrealizedPnl() >= 0 ? "+" : "") +
                        std::to_string(static_cast<long long>(s->unrealizedPnl())),
                    s->unrealizedPnl() >= 0 ? kBad : kGood));
        out.push_back(L("融资负债 " + money(static_cast<double>(s->loan())) + " ｜ 净持仓 " +
                            money(s->equity()) + " ｜ 杠杆 x" + std::to_string(s->leverage()),
                        s->loan() > 0 ? kBad : kText));
        out.push_back(L("现金 " + money(c->player->wallet().get()) + " ｜ 破产线：欠债 ≥ " +
                        money(static_cast<double>(c->config.balance().bankruptcyDebt))));
        out.push_back(R());
        const auto tokens = strutil::split(strutil::toLower(app_.input()));
        const bool typingBuy = !tokens.empty() &&
            (tokens.front() == "b" || tokens.front() == "1" || tokens.front() == "2" || tokens.front() == "3");
        const auto budget = typingBuy ? buyBudget(tokens, *c) : std::optional<int>{100};
        out.push_back(preview(*c, budget));
        out.push_back(L(feedback_.empty() ? "请选择交易操作。" : feedback_, kCyan));
        out.push_back(R());

        const auto& opts = s->leverageOptions();
        int li = 0;
        for (int i = 0; i < static_cast<int>(opts.size()); ++i)
            if (opts[i] == s->leverage()) li = i;
        int nextLev = opts[(li + 1) % opts.size()];
        out.push_back(L("[1:买入100] [2:买入1000] [3:最大买入] [4:清仓]"));
        out.push_back(L("[5:杠杆 x" + std::to_string(s->leverage()) + "→x" +
                        std::to_string(nextLev) + "] [6:学股市知识 -" +
                        std::to_string(c->config.balance().learnStockStaminaCost) + "体力] [q:返回]"));
        out.push_back(L("输入 1-6 快捷操作，或 b 100 / b all / s / l / learn / q", kDim));
        return out;
    }

    std::string hint() const override { return "1-6 快捷操作；b 金额|all / s / l / learn / q"; }
    unsigned fontSize() const override { return 16; }
    float lineHeight() const override { return 21.f; }

    void handleInput(const std::string& in) override {
        GameContext* c = app_.ctx();
        if (!c) return;
        std::string cmd = strutil::toLower(strutil::trim(in));
        if (cmd == "q" || cmd.empty()) {
            app_.screens().pop();
            return;
        }
        auto tokens = strutil::split(cmd);
        if (tokens[0] == "b" || cmd == "1" || cmd == "2" || cmd == "3") {
            const auto budget = buyBudget(tokens, *c);
            if (budget) clickBuy(*budget);
            else feedback_ = "买入失败：请输入 b <正整数金额> 或 b all。";
            return;
        }
        if (cmd == "4") { clickSellAll(); return; }
        if (cmd == "5") { clickCycleLeverage(); return; }
        if (cmd == "6") { clickLearn(); return; }
        if (tokens[0] == "s") { clickSellAll(); return; }
        if (tokens[0] == "l") { clickCycleLeverage(); return; }
        if (tokens[0] == "learn") {
            clickLearn();
            return;
        }
        feedback_ = "命令：1-6 快捷操作 / b <金额|all> / s / l / learn / q";
    }

private:
    static std::optional<int> buyBudget(const std::vector<std::string>& tokens, const GameContext& c) {
        if (tokens.size() == 1) {
            if (tokens[0] == "1") return 100;
            if (tokens[0] == "2") return 1000;
            if (tokens[0] == "3") return c.stock->maxBuyBudget(c.player->wallet().get());
        }
        if (tokens.size() != 2 || tokens[0] != "b") return std::nullopt;
        if (tokens[1] == "all") return c.stock->maxBuyBudget(c.player->wallet().get());
        int budget = 0;
        const auto& text = tokens[1];
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, budget);
        if (parsed.ec != std::errc{} || parsed.ptr != end || budget <= 0) return std::nullopt;
        return budget;
    }

    static Line preview(const GameContext& c, std::optional<int> budget) {
        if (!budget) return L("试算：请输入 b <正整数金额> 或 b all。", kAccent);
        const auto quote = c.stock->quoteBuy(*budget);
        const std::string prefix = "试算本金 " + std::to_string(*budget) + " 元：";
        if (quote.tooLarge) return L(prefix + "超过单笔金额上限。", kAccent);
        if (!quote.shares) return L(prefix + "不足一股。", kAccent);
        const bool affordable = c.player->wallet().canAfford(quote.cash);
        return L(prefix + std::to_string(quote.shares) + " 股，扣款 " + money(quote.cash) +
                 "（含佣金 " + money(quote.commission) + "）" + (affordable ? "" : "，现金不足。"),
                 affordable ? kCyan : kAccent);
    }

    void clickBuy(int yuan) {
        GameContext* c = app_.ctx();
        if (!c) return;
        TradeResult r = c->stock->buy(*c, yuan);
        feedback_ = r.ok ? r.msg : "买入失败：" + r.msg;
        if (r.ok) app_.checkAchievements();
        app_.checkBankruptcy();
    }

    void clickSellAll() {
        GameContext* c = app_.ctx();
        if (!c) return;
        TradeResult r = c->stock->sellAll(*c);
        feedback_ = r.msg;
        if (r.ok) app_.checkAchievements();
        app_.checkBankruptcy();
    }

    void clickCycleLeverage() {
        GameContext* c = app_.ctx();
        if (!c) return;
        const auto& opts = c->stock->leverageOptions();
        int cur = c->stock->leverage();
        int idx = 0;
        for (int i = 0; i < static_cast<int>(opts.size()); ++i)
            if (opts[i] == cur) idx = i;
        TradeResult r = c->stock->setLeverage(opts[(idx + 1) % opts.size()]);
        feedback_ = r.msg;
    }

    void clickLearn() {
        GameContext* c = app_.ctx();
        if (!c) return;
        ActionOutcome out = Session::runAction(*c, LearnStockCommand());
        c->lastFeedback = out.result.msg;
        feedback_ = out.result.msg;
        app_.finishAction(out);
    }

    std::string feedback_ = "股价随你的每次行动与周日结算走一根 K 线；买卖耗体力，新手慎用杠杆。";
};

// ---------------- 事件对话框 ----------------
class EventDialogScreen : public GuiScreen {
public:
    EventDialogScreen(GuiApp& app, const GameEvent* ev) : GuiScreen(app), ev_(ev) {
        modal_ = true;
    }
    const char* id() const override { return "event"; }

protected:
    bool clickAnywhere() const override { return resolved_; }
    std::vector<std::pair<std::string, std::string>> clickItems() const override {
        std::vector<std::pair<std::string, std::string>> items;
        if (!ev_) return items;
        for (std::size_t i = 0; i < ev_->choices.size(); ++i)
            items.push_back({"[" + std::to_string(i + 1) + "]", std::to_string(i + 1)});
        return items;
    }
    std::string title() const override {
        return ev_ ? "【" + ev_->name + "】" : "【事件】";
    }

    std::vector<Line> body() const override {
        if (!ev_) return {};
        std::vector<Line> out;
        out.push_back(L(ev_->text));
        out.push_back(R());
        if (!resolved_) {
            int i = 1;
            for (const auto& choice : ev_->choices)
                out.push_back(L("  [" + std::to_string(i++) + "] " + choice.text));
            out.push_back(R());
            out.push_back(L("输入选项编号："));
        } else {
            out.push_back(L(resultText_, kAccent));
            out.push_back(R());
            out.push_back(L("[回车] 继续"));
        }
        return out;
    }

    std::string hint() const override { return resolved_ ? "按 Enter 继续" : "输入 1-3 选择选项"; }

    void handleInput(const std::string& in) override {
        GameContext* c = app_.ctx();
        if (!c || !ev_) return;
        if (resolved_) {
            app_.screens().pop();
            return;
        }
        int idx = -1;
        try {
            idx = std::stoi(strutil::trim(in));
        } catch (...) {
            return; // 非数字输入忽略
        }
        if (idx >= 1 && idx <= static_cast<int>(ev_->choices.size())) {
            resultText_ = Session::applyChoice(*c, *ev_, idx - 1);
            resolved_ = true;
        }
    }

private:
    const GameEvent* ev_;
    bool resolved_ = false;
    std::string resultText_;
};

// ---------------- 周报 ----------------
class WeeklyReportScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "report"; }
    bool isModal() const override { return true; }

protected:
    bool clickAnywhere() const override { return true; }
    std::string title() const override {
        return "周日结算 · 第 " + std::to_string(app_.lastReport().week) + " 周结束";
    }

    std::vector<Line> body() const override {
        const auto& rep = app_.lastReport();
        std::vector<Line> out;
        for (const auto& l : rep.lines) out.push_back(L("  · " + l));
        out.push_back(R());
        out.push_back(L("现金：" + money(rep.moneyBefore) + " → " + money(rep.moneyAfter),
                        rep.moneyAfter >= rep.moneyBefore ? kGood : kBad));
        out.push_back(L(app_.chosenEnding() ? "[回车] 查看结局" : "[回车] 进入新的一周"));
        return out;
    }

    std::string hint() const override { return app_.chosenEnding() ? "按 Enter 查看结局" : "按 Enter 进入新的一周"; }

    void handleInput(const std::string&) override { app_.screens().pop(); }
};

// ---------------- 结局 ----------------
class EndingScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "ending"; }

protected:
    bool clickAnywhere() const override { return true; }
    std::string title() const override {
        const EndingDef* e = app_.chosenEnding();
        return e ? "结局 · 《" + e->title + "》" : "结局";
    }

    std::vector<Line> body() const override {
        GameContext* c = app_.ctx();
        const EndingDef* e = app_.chosenEnding();
        if (!c || !e) return {};
        std::vector<Line> out;
        out.push_back(L(EndingJudge::narrate(*e, *c)));
        out.push_back(L(""));
        out.push_back(R());
        int portfolio = c->trade->estimatePortfolioValue(*c);
        out.push_back(L("期末总资产（现金+库存估值）：" +
                        money(c->player->wallet().get() + portfolio) + "（目标 " +
                        money(c->config.balance().targetMoney) + "）"));
        if (c->flags->has("bankrupt"))
            out.push_back(L("债务状况：欠债 ￥" + std::to_string(-c->player->wallet().get()) +
                                " —— 征信已破产，本项目提前终止",
                            kBad));
        out.push_back(L("平时分：" + std::to_string(c->player->studyScore()) +
                        (c->flags->has("failed") ? "（挂科）" : "（未挂科）")));
        out.push_back(L("好感：室友 " + std::to_string(c->npcs->affinity("roommate")) +
                        " ｜ 学长 " + std::to_string(c->npcs->affinity("senior")) + " ｜ 学姐 " +
                        std::to_string(c->npcs->affinity("xuejie"))));
        out.push_back(L("本学期交易笔数：" + std::to_string(c->player->ledger().size())));
        out.push_back(R());
        out.push_back(L("[回车] 回到标题"));
        return out;
    }

    std::string hint() const override { return "按 Enter 回到标题"; }

    void handleInput(const std::string&) override { app_.backToTitle(); }
};

// ---------------- 校园社交 ----------------
class SocialScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "social"; }

    void onEnter() override {
        auto* c = app_.ctx();
        const auto* location = c->config.location(c->locationId);
        if (!location) return;
        npc_ = location->npcId;
        const auto* npc = c->config.npc(npc_);
        const auto* pool = c->config.socialPool(npc_);
        if (!npc || !pool || pool->positive.empty() || pool->neutral.empty() || pool->negative.empty()) return;
        title_ = "社交 · " + npc->name;
        options_ = {{pool->positive[c->rng.next() % pool->positive.size()], 5},
                    {pool->neutral[c->rng.next() % pool->neutral.size()], 0},
                    {pool->negative[c->rng.next() % pool->negative.size()], -5}};
        for (std::size_t i = options_.size() - 1; i > 0; --i)
            std::swap(options_[i], options_[c->rng.next() % (i + 1)]);
    }

protected:
    std::string title() const override { return title_; }
    std::vector<Line> body() const override {
        std::vector<Line> out;
        if (options_.empty()) out.push_back(L("此处暂时没有可以聊天的人。"));
        else out.push_back(L(app_.ctx()->events->storyHint(npc_, *app_.ctx())));
        out.push_back(L(app_.ctx()->events->relayHint(*app_.ctx())));
        for (std::size_t i = 0; i < options_.size(); ++i)
            out.push_back(L("[" + std::to_string(i + 1) + "] " + options_[i].first));
        out.push_back(L("[q] 返回校园"));
        return out;
    }
    std::vector<std::pair<std::string, std::string>> clickItems() const override {
        return {{"[1]", "1"}, {"[2]", "2"}, {"[3]", "3"}, {"[q]", "q"}};
    }
    void handleInput(const std::string& input) override {
        if (input == "q" || input.empty()) {
            app_.screens().pop();
        } else if (input.size() == 1 && input[0] >= '1' && input[0] <= '3') {
            const auto i = static_cast<std::size_t>(input[0] - '1');
            if (i >= options_.size()) return;
            const auto& [text, delta] = options_[i];
            auto command = std::make_unique<SocialPickCommand>(npc_, text, delta);
            app_.screens().pop();
            app_.performAction(std::move(command));
        }
    }
private:
    std::string npc_;
    std::string title_ = "社交";
    std::vector<std::pair<std::string, int>> options_;
};

// ---------------- 成就 ----------------
class AchievementsScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "achievements"; }

protected:
    std::vector<std::pair<std::string, std::string>> clickItems() const override {
        return {{"[p]", "p"}, {"[n]", "n"}, {"[q]", "q"}};
    }
    std::string title() const override {
        const auto& c = *app_.ctx();
        return "成就 · 已解锁 " + std::to_string(c.unlockedAchievementCount()) +
               "/" + std::to_string(c.config.achievements().size());
    }
    std::vector<Line> body() const override {
        const auto& c = *app_.ctx();
        const auto& achievements = c.config.achievements();
        std::vector<Line> out;
        out.push_back(L("第 " + std::to_string(page_ + 1) + "/" +
                        std::to_string(pageCount()) + " 页", kDim));
        const std::size_t first = page_ * kPageSize;
        const std::size_t last = std::min(first + kPageSize, achievements.size());
        for (std::size_t i = first; i < last; ++i) {
            const auto& a = achievements[i];
            const bool unlocked = c.flags->has("ach_" + a.id);
            out.push_back(L((unlocked ? "已解锁  " : "未解锁  ") + a.name, unlocked ? kAccent : kDim));
            if (unlocked) {
                out.push_back(L(a.desc));
                out.push_back(L("获取条件：" + a.hint, kDim));
            }
            out.push_back(R());
        }
        std::string nav;
        if (page_ > 0) nav += "[p] 上一页  ";
        if (page_ + 1 < pageCount()) nav += "[n] 下一页  ";
        out.push_back(L(nav + "[q] 返回"));
        if (!feedback_.empty()) out.push_back(L(feedback_, kCyan));
        return out;
    }
    std::string hint() const override { return "输入暗码并按回车，也可使用 p / n 翻页"; }
    void handleInput(const std::string& input) override {
        const std::string cmd = strutil::toLower(strutil::trim(input));
        if (cmd == "q" || cmd.empty()) app_.screens().pop();
        else if (cmd == "p") { if (page_) --page_; }
        else if (cmd == "n") { if (page_ + 1 < pageCount()) ++page_; }
        else if (app_.ctx()->redeemAchievementCode(cmd)) {
            page_ = 0;
            feedback_ = "全部成就已解锁，可通过存档保留。";
        } else feedback_ = "暗码不正确。";
    }

private:
    std::size_t pageCount() const {
        const auto count = app_.ctx()->config.achievements().size();
        return std::max<std::size_t>(1, (count + kPageSize - 1) / kPageSize);
    }
    static constexpr std::size_t kPageSize = 3;
    std::size_t page_ = 0;
    std::string feedback_;
};

// ---------------- 校园（主界面） ----------------
class CampusScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "campus"; }

protected:
    std::vector<std::pair<std::string, std::string>> clickItems() const override {
        return {{"[1]", "1"}, {"[2]", "2"}, {"[3]", "3"}, {"[4]", "4"},
                {"[5]", "5"}, {"[6]", "6"}, {"[x]", "x"},
                {"[7]", "7"}, {"[8]", "8"}, {"[9]", "9"}, {"[0]", "0"},
                {"[a]", "a"}, {"[h]", "h"}, {"[q]", "q"}};
    }
    std::string title() const override {
        GameContext* c = app_.ctx();
        if (!c) return "校园";
        return "第 " + std::to_string(c->time->week()) + " 周 · " + c->time->dayName() +
               " " + c->time->clockText() + " " + c->time->weatherName();
    }

    std::vector<Line> body() const override {
        GameContext* c = app_.ctx();
        if (!c) return {};
        const LocationDef* loc = c->config.location(c->locationId);
        std::vector<Line> out;
        out.push_back(L("现金 " + money(c->player->wallet().get()) + "  ｜ 平时分 " +
                            std::to_string(c->player->studyScore()) + " ｜ 体力 " +
                            std::to_string(c->player->energy().get()) + "/" +
                            std::to_string(c->player->energy().max()) + " ｜ 背包 " +
                            std::to_string(c->player->inventory().usedSlots()) + "/" +
                            std::to_string(c->player->inventory().capacity()) + " 格",
                        kGood));
        out.push_back(L("当前地点：" + std::string(loc ? loc->name : c->locationId) +
                        "（目标：期末总资产 ≥ " + money(c->config.balance().targetMoney) +
                        "，不挂科）"));
        if (!c->rumors.empty()) {
            out.push_back(R());
            for (const auto& r : c->rumors) out.push_back(L(r, kMagenta));
        }
        out.push_back(R());
        if (!c->lastFeedback.empty()) out.push_back(L(c->lastFeedback, kCyan));
        out.push_back(R());

        std::string social = "[5]社交";
        if (loc && !loc->npcId.empty() && c->config.npc(loc->npcId))
            social = "[5]社交(" + c->config.npc(loc->npcId)->name + ")";
        out.push_back(L("[1]移动  [2]市场  [3]打工  [4]学习  " + social + "  [6]睡觉  [x]炒股"));
        out.push_back(L("[7]背包  [8]快进到周日  [9]存档  [0]读档  [a]成就  [h]帮助  [q]回标题"));
        return out;
    }

    std::string hint() const override { return "输入 1-9 / x / a / h / q 后按 Enter"; }

    void handleInput(const std::string& in) override {
        std::string cmd = strutil::toLower(in);
        if (cmd == "1") app_.screens().push(std::make_unique<TravelScreen>(app_));
        else if (cmd == "2") app_.screens().push(std::make_unique<MarketScreen>(app_));
        else if (cmd == "3") app_.performAction(std::make_unique<WorkCommand>());
        else if (cmd == "4") app_.performAction(std::make_unique<StudyCommand>());
        else if (cmd == "5") app_.screens().push(std::make_unique<SocialScreen>(app_));
        else if (cmd == "6") app_.performAction(std::make_unique<SleepCommand>());
        else if (cmd == "7") app_.screens().push(std::make_unique<InventoryScreen>(app_));
        else if (cmd == "8") app_.finishWeekNow();
        else if (cmd == "9") app_.screens().push(std::make_unique<SaveLoadScreen>(app_, true));
        else if (cmd == "0") app_.screens().push(std::make_unique<SaveLoadScreen>(app_, false));
        else if (cmd == "x") app_.screens().push(std::make_unique<StockScreen>(app_));
        else if (cmd == "a") app_.screens().push(std::make_unique<AchievementsScreen>(app_));
        else if (cmd == "h") app_.screens().push(std::make_unique<HelpScreen>(app_));
        else if (cmd == "q") app_.backToTitle();
    }
};

// ---------------- 标题 ----------------
class TitleScreen : public GuiScreen {
public:
    using GuiScreen::GuiScreen;
    const char* id() const override { return "title"; }

protected:
    std::vector<std::pair<std::string, std::string>> clickItems() const override {
        return {{"[1]", "1"}, {"[2]", "2"}, {"[3]", "3"}, {"[0]", "0"}};
    }
    std::string title() const override { return "《黄埔江上又一人》 · 校园浮生录"; }

    std::vector<Line> body() const override {
        return {
            L(""),
            L("     别人向东追日出，你向西赶日落。", kCyan),
            L("     一个大学生的十八周校园经营。"),
            L(""),
            L("[1] 新学期开始    [2] 读取存档    [3] 玩法说明    [0] 退出"),
            L(""),
            L("（面向对象程序设计课程项目 · 垂直切片 demo）", kDim),
        };
    }

    std::string hint() const override { return "输入 1 / 2 / 3 / 0 后按 Enter"; }
    unsigned fontSize() const override { return 22; }
    float lineHeight() const override { return 34.f; }

    void handleInput(const std::string& in) override {
        std::string cmd = strutil::toLower(in);
        if (cmd == "1") app_.newGame();
        else if (cmd == "2") app_.screens().push(std::make_unique<SaveLoadScreen>(app_, false));
        else if (cmd == "3") app_.screens().push(std::make_unique<HelpScreen>(app_));
        else if (cmd == "0") app_.exitApp();
    }
};

// ============================================================
// GuiScreen::render：把子类的 title/body/hint 交给 GuiApp 画
// ============================================================
void GuiScreen::render() {
    app_.drawPage(title(), body(), hint(), fontSize(), lineHeight());
}

// ============================================================
// 点击支持：只把“点中的标记”翻译成原来的命令字符串，
// 然后调用同一个 handleInput()，不新增任何规则。
// ============================================================
bool GuiScreen::handleClick(const std::string& lineText, float localX) {
    if (clickAnywhere()) {
        handleInput("");
        return true;
    }
    const auto items = clickItems();
    if (items.empty() || lineText.empty()) return false;
    const std::string cmd = clickByMarkers(lineText, localX, items);
    if (cmd.empty()) return false;
    handleInput(cmd);
    return true;
}

std::string GuiScreen::clickByMarkers(
    const std::string& lineText, float localX,
    const std::vector<std::pair<std::string, std::string>>& items) {
    // 点在文字右侧的空白处不算点击，避免误触最后一项
    if (localX < 0.f || localX > app_.textWidth(lineText, fontSize())) return "";
    struct Hit {
        float x = 0.f;
        std::string cmd;
    };
    std::vector<Hit> hits;
    for (const auto& item : items) {
        const std::size_t pos = lineText.find(item.first);
        if (pos == std::string::npos) continue;
        hits.push_back({app_.textWidth(lineText.substr(0, pos), fontSize()), item.second});
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.x < b.x; });
    for (std::size_t i = 0; i < hits.size(); ++i) {
        const float right = (i + 1 < hits.size()) ? hits[i + 1].x : 1.0e9f;
        if (localX >= hits[i].x && localX < right) return hits[i].cmd;
    }
    return "";
}

// ============================================================
// GuiApp 的实现
// ============================================================
GuiApp::GuiApp(const std::string& dataDir, const std::string& saveDir, std::uint64_t seed)
    : window_(sf::VideoMode(kCanvasSize), "黄埔江上又一人 · 最简 SFML 图形界面"),
      config_(dataDir),
      rng_(seed),
      saves_(saveDir) {
    const char* fonts[] = {"C:/Windows/Fonts/simhei.ttf", "C:/Windows/Fonts/msyh.ttc",
                           "C:/Windows/Fonts/Deng.ttf"};
    bool loaded = false;
    for (const char* path : fonts) {
        if (font_.openFromFile(path)) {
            loaded = true;
            break;
        }
    }
    if (!loaded) throw std::runtime_error("找不到中文字体（试过 simhei.ttf / msyh.ttc / Deng.ttf）");

    const auto logoPath = std::filesystem::path(dataDir) / "branding" / "shu_logo.png";
    if (std::filesystem::exists(logoPath) && logoTexture_.loadFromFile(logoPath)) {
        logoTexture_.setSmooth(true);
        hasLogo_ = true;
    }
    window_.setFramerateLimit(60);
    window_.setKeyRepeatEnabled(false);
    updateView(window_.getSize());
}

void GuiApp::run() {
    unsigned frame = 0;
    while (window_.isOpen() && running_) {
        handleEvents();
        if (!window_.isOpen()) break;

        resolveFlow();
        if (IScreen* top = screens_.top()) top->render();

        const bool last = autoFrames != 0 && ++frame >= autoFrames;
        if (last || screenshotRequested_) {
            screenshot();
            screenshotRequested_ = false;
        }
        window_.display();
        if (last) window_.close();
    }
}

void GuiApp::handleEvents() {
    while (const std::optional<sf::Event> event = window_.pollEvent()) {
        if (event->is<sf::Event::Closed>()) {
            window_.close();
            return;
        }
        if (const auto* resized = event->getIf<sf::Event::Resized>()) {
            updateView(resized->size);
        } else if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
            switch (key->code) {
            case sf::Keyboard::Key::Enter: submit(); break;
            case sf::Keyboard::Key::Backspace:
                if (!input_.empty()) input_.pop_back();
                break;
            case sf::Keyboard::Key::F12: screenshotRequested_ = true; break;
            default: break;
            }
        } else if (const auto* text = event->getIf<sf::Event::TextEntered>()) {
            const char32_t ch = text->unicode;
            if (ch >= 32 && ch < 127 && input_.size() < 64) input_.push_back(static_cast<char>(ch));
        } else if (const auto* mouse = event->getIf<sf::Event::MouseButtonPressed>()) {
            if (mouse->button == sf::Mouse::Button::Left) handleClick(mouse->position);
        }
    }
}

void GuiApp::updateView(sf::Vector2u size) {
    if (size.x == 0 || size.y == 0) return;
    const float scale = std::min(float(size.x) / kCanvasSize.x, float(size.y) / kCanvasSize.y);
    const sf::Vector2f viewportSize{kCanvasSize.x * scale / size.x, kCanvasSize.y * scale / size.y};
    const sf::Vector2f viewportOrigin = (sf::Vector2f{1.f, 1.f} - viewportSize) / 2.f;
    view_.setViewport(sf::FloatRect(viewportOrigin, viewportSize));
    window_.setView(view_);
}

// 鼠标左键：先按上一帧记录的行位置找到被点中的那一行，
// 再交给当前屏幕把“标记”翻译成原命令。
void GuiApp::handleClick(sf::Vector2i pixel) {
    if (clickLines_.empty() || !window_.getViewport(view_).contains(pixel)) return;
    const sf::Vector2f pos = window_.mapPixelToCoords(pixel, view_);
    IScreen* top = screens_.top();
    if (!top) return;
    auto* gui = dynamic_cast<GuiScreen*>(top);
    if (!gui) return;

    for (const auto& line : clickLines_) {
        if (pos.y >= line.top && pos.y < line.bottom) {
            if (gui->handleClick(line.text, pos.x - 40.f)) {
                input_.clear();
                clickLines_.clear(); // 页面可能已切换，本帧后续点击不再用旧坐标
                return;
            }
            break;
        }
    }
    // 没有点中具体行：交给“任意点击继续”的页面（背包/周报/结局/帮助/事件结果）
    if (gui->handleClick("", -1.f)) {
        input_.clear();
        clickLines_.clear();
    }
}

void GuiApp::submit() {
    IScreen* top = screens_.top();
    if (!top) return;
    std::string cmd = input_;
    input_.clear();
    clickLines_.clear();
    top->handleInput(cmd); // 屏幕内部决定 push/pop/执行行动
}

void GuiApp::resolveFlow() {
    screens_.flushGraveyard();
    if (!ctx_) {
        if (screens_.empty()) screens_.push(std::make_unique<TitleScreen>(*this));
        return;
    }
    // 待弹窗（周报/事件）依序入栈；模态弹窗显示期间等待
    while (!pendingDialogs_.empty()) {
        if (screens_.topIsModal()) break;
        screens_.push(std::move(pendingDialogs_.front()));
        pendingDialogs_.pop_front();
    }
    if (screens_.empty()) {
        if (endingPending_) {
            endingPending_ = false;
            screens_.push(std::make_unique<EndingScreen>(*this));
        } else {
            screens_.push(std::make_unique<CampusScreen>(*this));
        }
    }
}

// ---------------- 流程：与 Game.cpp 一一对应 ----------------
void GuiApp::newGame() {
    ctx_ = std::make_unique<GameContext>(config_, rng_, bus_);
    ctx_->initNewGame();
    screens_.popAll();
    pendingDialogs_.clear();
    endingPending_ = false;
    chosenEnding_ = nullptr;
    ctx_->lastFeedback = "开学了。启动资金 ￥" +
                         std::to_string(config_.balance().startMoney) +
                         "，这学期不再向家里要钱。";
    // 第 1 周固定节点（开学事件）入队
    for (const GameEvent* ev : ctx_->events->fixedForWeek(1, *ctx_)) queueEventDialog(ev);
}

bool GuiApp::loadGame(int slot, std::string& err) {
    Json data = saves_.load(slot, &err);
    if (data.is_null()) return false;
    const Json priorRng = rng_.toJson();
    try {
        auto loaded = std::make_unique<GameContext>(config_, rng_, bus_);
        loaded->loadFromJson(data);
        if (data.contains("rng")) rng_.fromJson(data["rng"]);
        ctx_ = std::move(loaded);
        screens_.popAll();
        pendingDialogs_.clear();
        endingPending_ = false;
        chosenEnding_ = nullptr;
        // 周结算先写自动档，再显示新周固定事件。恢复未选的节点，手动档不补播。
        if (ctx_->storyEnded()) {
            chosenEnding_ = EndingJudge::judge(*ctx_);
            endingPending_ = true;
        } else if (slot == SaveManager::kAutoSlot) {
            for (const auto* ev : ctx_->events->fixedForWeek(ctx_->time->week(), *ctx_))
                queueEventDialog(ev);
        }
        return true;
    } catch (const std::exception& e) {
        rng_.fromJson(priorRng);
        err = std::string("读档失败: ") + e.what();
        return false;
    }
}

bool GuiApp::saveGame(int slot, std::string& err) {
    if (!ctx_) {
        err = "当前没有进行中的游戏";
        return false;
    }
    Json data = ctx_->toJson();
    data["version"] = 1;
    data["rng"] = rng_.toJson();
    data["meta"]["week"] = ctx_->time->week();
    data["meta"]["money"] = ctx_->player->wallet().get();
    return saves_.save(slot, data, &err);
}

void GuiApp::performAction(std::unique_ptr<ICommand> cmd) {
    GameContext* c = ctx_.get();
    if (!c || !cmd) return;
    ActionOutcome out = Session::runAction(*c, *cmd);
    c->lastFeedback = out.result.msg;
    finishAction(out);
}

void GuiApp::finishAction(const ActionOutcome& out) {
    if (out.event) queueEventDialog(out.event);
    if (out.result.ok) checkAchievements();
    checkBankruptcy();
    if (out.weekAdvanced) requestEndWeek();
}

void GuiApp::checkAchievements() {
    for (const auto& name : ctx_->checkAchievements())
        ctx_->lastFeedback += "\n成就解锁：" + name;
}

void GuiApp::checkBankruptcy() {
    GameContext* c = ctx_.get();
    if (!c || endingPending_ || chosenEnding_) return;
    if (!c->time->isSemesterOver() && c->storyEnded()) {
        chosenEnding_ = EndingJudge::judge(*c);
        bus_.publish(EndingDecidedEvent{chosenEnding_->id, chosenEnding_->title});
        endingPending_ = true;
        pendingDialogs_.clear();
        screens_.popAll(); // 当前界面全部退役，resolveFlow 会推入结局屏
    }
}

void GuiApp::finishWeekNow() {
    GameContext* c = ctx_.get();
    if (!c || endingPending_ || c->time->isSemesterOver()) return;
    bool rolled;
    do {
        rolled = c->time->advanceDay();
        c->player->energy().restoreFull();
        c->handleNewDay();
        c->stock->onTick(*c);
    } while (!rolled && !c->time->isSemesterOver());
    checkBankruptcy();
    requestEndWeek();
}

void GuiApp::requestEndWeek() {
    GameContext* c = ctx_.get();
    if (!c || endingPending_ || chosenEnding_) return;

    WeekSettlement settle(*c);
    lastReport_ = settle.run();

    // 每周日自动存档（与 Game::requestEndWeek 一致）
    std::string err;
    saveGame(SaveManager::kAutoSlot, err);

    queueWeeklyReport(); // 周报关闭后再弹出新周剧情
    if (c->storyEnded()) {
        chosenEnding_ = EndingJudge::judge(*c);
        bus_.publish(EndingDecidedEvent{chosenEnding_->id, chosenEnding_->title});
        endingPending_ = true;
        screens_.popAll(); // 校园退役，周报关闭后直接进结局
    } else {
        for (const GameEvent* ev : c->events->fixedForWeek(c->time->week(), *c))
            queueEventDialog(ev);
    }
}

void GuiApp::backToTitle() {
    ctx_.reset();
    pendingDialogs_.clear();
    endingPending_ = false;
    chosenEnding_ = nullptr;
    screens_.popAll();
}

void GuiApp::queueEventDialog(const GameEvent* ev) {
    if (ev) pendingDialogs_.push_back(std::make_unique<EventDialogScreen>(*this, ev));
}

void GuiApp::queueWeeklyReport() {
    pendingDialogs_.push_back(std::make_unique<WeeklyReportScreen>(*this));
}

// ---------------- 绘制 ----------------
void GuiApp::drawLogo() {
    if (!hasLogo_) return;
    const sf::Vector2u size = logoTexture_.getSize();
    if (size.x == 0 || size.y == 0) return;

    constexpr float height = 44.0f;
    constexpr float centerX = 1237.0f;
    const float scale = height / size.y;
    const float width = size.x * scale;
    sf::CircleShape backing(26.0f);
    backing.setFillColor(sf::Color(221, 228, 237, 210));
    backing.setPosition({centerX - 26.0f, 6.0f});
    window_.draw(backing);

    sf::Sprite logo(logoTexture_);
    logo.setScale({scale, scale});
    logo.setPosition({centerX - width / 2.0f, 10.0f});
    window_.draw(logo);
}

void GuiApp::drawPage(const std::string& title,
                      const std::vector<Line>& body,
                      const std::string& hint,
                      unsigned fontSize,
                      float lineHeight) {
    window_.clear();
    sf::RectangleShape page(sf::Vector2f{float(kCanvasSize.x), float(kCanvasSize.y)});
    page.setFillColor(kBg);
    window_.draw(page);
    clickLines_.clear();

    // 顶部标题栏
    sf::RectangleShape topBar({1280.f, 64.f});
    topBar.setPosition({0.f, 0.f});
    topBar.setFillColor(kBar);
    window_.draw(topBar);
    drawLogo();
    drawText(title, 40.f, 18.f, 25, kAccent);
    sf::RectangleShape topLine({1280.f, 1.f});
    topLine.setPosition({0.f, 64.f});
    topLine.setFillColor(kLine);
    window_.draw(topLine);

    // 正文
    float y = 88.f;
    for (const Line& l : body) {
        if (l.rule) {
            drawRule(y + 8.f);
            y += 20.f;
        } else {
            const float top = y;
            y = drawWrapped(l.text, 40.f, y, 1200.f, l.color, fontSize, lineHeight);
            // 记录这一行的实际纵向范围，鼠标点击时用它反查“点中了哪一行”
            if (!l.text.empty()) clickLines_.push_back({l.text, top, y});
        }
        if (y > 620.f) break; // 放不下就截断，保证输入栏永远可见
    }

    // 底部输入栏
    sf::RectangleShape inputBar({1280.f, 80.f});
    inputBar.setPosition({0.f, 640.f});
    inputBar.setFillColor(kBar);
    window_.draw(inputBar);
    sf::RectangleShape inputLine({1280.f, 1.f});
    inputLine.setPosition({0.f, 640.f});
    inputLine.setFillColor(kLine);
    window_.draw(inputLine);

    drawText("> " + input_ + "_", 40.f, 656.f, 20, kText);
    drawText(hint, 40.f, 692.f, 14, kDim);
}

void GuiApp::drawString(const sf::String& s, float x, float y, unsigned size, sf::Color color) {
    if (s.getSize() == 0) return;
    sf::Text text(font_, s, size);
    text.setFillColor(color);
    const sf::FloatRect b = text.getLocalBounds();
    text.setPosition({x - b.position.x, y - b.position.y});
    window_.draw(text);
}

void GuiApp::drawText(const std::string& s, float x, float y, unsigned size, sf::Color color) {
    drawString(u8(s), x, y, size, color);
}

float GuiApp::textWidth(const std::string& s, unsigned size) {
    if (s.empty()) return 0.f;
    sf::Text text(font_, u8(s), size);
    return text.getLocalBounds().size.x;
}

float GuiApp::drawWrapped(const std::string& text, float x, float y, float maxWidth,
                          sf::Color color, unsigned size, float lineHeight) {
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find('\n', start);
        const std::string para =
            text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        y = drawParagraph(para, x, y, maxWidth, color, size, lineHeight);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return y;
}

float GuiApp::drawParagraph(const std::string& text, float x, float y, float maxWidth,
                            sf::Color color, unsigned size, float lineHeight) {
    if (text.empty()) return y + lineHeight;

    const sf::String s = u8(text);
    sf::String cur;
    sf::Text measure(font_, sf::String(), size);
    for (std::size_t i = 0; i < s.getSize(); ++i) {
        sf::String next = cur;
        next += sf::String(s[i]); // 逐字加，保证不会把 UTF-8 汉字切成两半
        measure.setString(next);
        if (measure.getLocalBounds().size.x > maxWidth && cur.getSize() > 0) {
            drawString(cur, x, y, size, color);
            y += lineHeight;
            cur = sf::String(s[i]);
        } else {
            cur = next;
        }
    }
    if (cur.getSize() > 0) {
        drawString(cur, x, y, size, color);
        y += lineHeight;
    }
    return y;
}

void GuiApp::drawRule(float y) {
    sf::RectangleShape line({1200.f, 1.f});
    line.setPosition({40.f, y});
    line.setFillColor(kLine);
    window_.draw(line);
}

void GuiApp::screenshot() {
    sf::Texture texture;
    if (!texture.resize(window_.getSize())) return;
    texture.update(window_);
    (void)texture.copyToImage().saveToFile("screenshot.png");
}

// ============================================================
// main：数据目录 / 种子 / 测试帧数
// 默认值和控制台版一致：data、20260901，不主动改任何游戏参数。
// ============================================================
int main(int argc, char** argv) {
    std::string dataDir = "data";
    std::string saveDir = "sfml-saves";
    std::uint64_t seed = 20260901;
    unsigned frames = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--data" && i + 1 < argc) dataDir = argv[++i];
        else if (a == "--seed" && i + 1 < argc) seed = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--frames" && i + 1 < argc) frames = static_cast<unsigned>(std::atoi(argv[++i]));
    }

    // 兼容从 build/ 目录启动：向上找 data/
    namespace fs = std::filesystem;
    if (!fs::exists(dataDir + "/balance.json")) {
        if (fs::exists("../data/balance.json")) {
            dataDir = "../data";
            saveDir = "../sfml-saves";
        } else if (fs::exists("../../data/balance.json")) {
            dataDir = "../../data";
            saveDir = "../../sfml-saves";
        }
    }

    try {
        GuiApp app(dataDir, saveDir, seed);
        app.autoFrames = frames;
        app.run();
    } catch (const std::exception& e) {
        std::printf("[启动失败] %s\n", e.what());
        return 1;
    }
    return 0;
}
