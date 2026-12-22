// 功能导读  从消息处理函数 wndProc 找输入，从 onButtonDirect 找按钮分支，从 performAction 进入对局，最后回到 drawApp 看片段如何显示。
// 跨文件追踪  F01、F02、F03、F04、F05、F06、F08、F12、F14、F15、F16、F17、F19、F20、F21、F22、F23、F24。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
//
// E01  天  找到窗口启动和自测入口
// 程序入口读取启动选项，建立窗口和消息循环。自测入口可单独运行规则与界面流程。
// 自测  分别找到正常启动和自测的分支，辨认它们何时共用逻辑。
// ============================================================
// [main] GUI 完整版入口（v1.3.0 校园经营版）
// Win32 + GDI 窗口界面、地点贴图与 WinMM 循环配乐。
// 窗口把玩家的选择交给游戏规则。绘图与测试分别放在单独的文件中。
#include "Canvas.h"
#include "StockChart.h"
// 用法：huangpu_gui.exe [--data 目录] [--seed N] [--selftest]
// 成就页展示规则：已解锁 → 名字 + 描述 + 获取条件；
//                未解锁 → 只显示名字。
// ============================================================
#include <windows.h>
#include "GuiAudio.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <array>
#include "SceneTextures.h"
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

#include "actions/Commands.h"
#include "ui/SocialMenu.h"
#include "util/StringUtils.h"
#include "core/ConfigDefs.h"
#include "core/ConfigManager.h"
#include "core/EventBus.h"
#include "core/GameContext.h"
#include "core/ICommand.h"
#include "core/Random.h"
#include "core/Session.h"
#include "core/WeekSettlement.h"
#include "economy/Market.h"
#include "events/EndingJudge.h"
#include "events/EventScheduler.h"
#include "events/GameEvent.h"
#include "player/Inventory.h"
#include "player/GoalTracker.h"
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "save/SaveManager.h"
#include "util/JsonUtil.h"
#include "stock/StockSystem.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"


using namespace ui;

enum Screen { SC_TITLE, SC_CAMPUS, SC_TRAVEL, SC_MARKET, SC_INV, SC_SOCIAL, SC_STOCK, SC_SAVELOAD, SC_ACH, SC_HELP, SC_LOG };

// E05  天  把对局结果交回页面
// 窗口接收一次行动的结果，把消息、人物选择和周报排入对应流程。读档成功后才替换原来的对局。
// 自测  送礼之后先阅读回应，再按回车进入人物邀请。
class GuiApp {
public:
    ConfigManager cfg;
    Random rng;
    EventBus bus;
    SaveManager saves;
    std::unique_ptr<GameContext> ctx;

    Screen sc = SC_TITLE;
    bool saveMode_ = false;
    int scrollOffset_ = 0;
    int scrollLimit_ = 0;
    int scrollPage_ = 0;
    bool achievementCodeActive_ = false;
    std::string achievementCode_;
    std::string achievementFeedback_;

    void resetScroll() { scrollOffset_ = scrollLimit_ = scrollPage_ = 0; }
    int chartBars_ = 32; // 可见 K 线根数
    // R14：自定义金额输入
    int scenario_ = 0; // hypothetical change in percent for a single order
    bool inputActive_ = false;
    std::string inputStr_;
    // R13：大额交易/删档确认弹窗
    struct PendingConfirm {
        bool active = false;
        int code = 0;
        int arg = 0;
        std::string text;
    } confirm_;
    // R3：消息日志（最近行动反馈，独立屏幕可查）
    std::deque<std::string> msgLog_;
    void pushMsg(const std::string& m) {
        size_t start = 0;
        while (start < m.size()) {
            size_t end = m.find('\n', start);
            std::string line = m.substr(start, end == std::string::npos ? std::string::npos : end - start);
            start = (end == std::string::npos) ? m.size() : end + 1;
            if (!line.empty()) msgLog_.push_back(line);
        }
        while (msgLog_.size() > 30) msgLog_.pop_front();
    }
    std::string mkFeedback_ = "可买数受当日限购和本地库存限制，库存每日补充。";
    std::string saveDir_; // R6：GUI 配置文件目录
    std::string slFeedback_;
    std::string soFeedback_;
    static constexpr const char* kStockIntro = "选一档本金查看预计扣款。每次成交消耗体力，行动推进后刷新 K 线。";
    std::string stFeedback_ = kStockIntro;
    // 社交
    SocialMenu social_;
    std::string soChoice_;
    // 事件弹窗
    const GameEvent* evCur_ = nullptr;
    bool evResolved_ = false;
    std::string evResult_;
    std::deque<const GameEvent*> evQueue_;
    // 周报
    WeekSettlement::Report rep_;
    bool repActive_ = false;
    bool endAfterRep_ = false;
    // 结局
    const EndingDef* ending_ = nullptr;
    int endingPage_ = 0;
    bool quit_ = false;

    GuiApp(const std::string& dataDir, const std::string& saveDir, std::uint64_t seed)
        : cfg(dataDir), rng(seed), saves(saveDir), saveDir_(saveDir) {}

    // ---- R6：GUI 配置持久化（静音/音量/K 线根数），损坏或缺失按默认处理 ----
    void saveGuiConfig() {
        try {
            ju::saveFile(saveDir_ + "/gui_config.json",
                         Json{{"muted", audio::muted()},
                              {"volume", audio::volume()},
                              {"chartBars", chartBars_}});
        } catch (...) { // 写失败不影响游戏
        }
    }
    void loadGuiConfig() {
        try {
            Json j = ju::loadFile(saveDir_ + "/gui_config.json");
            audio::setMuted(ju::getOr(j, "muted", false));
            audio::setVolume(ju::getOr(j, "volume", 2));
            const int cb = ju::getOr(j, "chartBars", 32);
            if (cb == 16 || cb == 32 || cb == 48 || cb == 96) chartBars_ = cb;
        } catch (...) { // 首次启动无配置文件
        }
    }

    // ---- 模态优先级：结局 > 周报 > 事件 > 普通屏 ----
    bool endingActive() const { return ending_ != nullptr; }
    bool modalActive() const { return endingActive() || repActive_ || evCur_; }

    // BGM 跟随地点（不同地点不同主题曲；炒股屏主题优先，离开后自动回落）
    // F24.04  地点变化后将当前位置交给声音模块，让它决定应播放哪一首音乐。
    void syncBgmToLocation() {
        if (!ctx || sc == SC_STOCK) return;
        audio::switchTrack(audio::trackForLocation(ctx->locationId));
    }

    // ---- 流程（与 Game.cpp 同一套编排） ----
    // F03.04  进入新游戏。沿着 ctx 的创建进入 GameContext 构造函数，再看 initNewGame 给这局设置什么。
    void newGame() {
        ctx = std::make_unique<GameContext>(cfg, rng, bus);
        ctx->initNewGame();
        msgLog_.clear();
        evQueue_.clear();
        evCur_ = nullptr;
        evResolved_ = false;
        repActive_ = false;
        endAfterRep_ = false;
        ending_ = nullptr;
        endingPage_ = 0;
        sc = SC_CAMPUS;
        mkFeedback_ = "可买数受当日限购和本地库存限制，库存每日补充。";
        ctx->lastFeedback = "开学了。启动资金 ¥" + std::to_string(cfg.balance().startMoney) +
                            "，这学期不再向家里要钱。\n提示：移动 → 市场低买高卖；打工稳赚不赔；"
                            "24:00 前回宿舍睡觉（熬过凌晨 2 点会昏迷）；校园按钮下有耗时/体力标注。";
        // F03.09  取第 1 周满足条件的固定事件，按顺序排队。popNextEvent 每次只显示队首的一件。
        for (const GameEvent* ev : ctx->events->fixedForWeek(1, *ctx)) evQueue_.push_back(ev);
        audio::play("settle");
        syncBgmToLocation(); // 开局在宿舍 → 校园主题
        popNextEvent();
    }

    bool loadGame(int slot, std::string& err) {
        // F17.03  玩家选中存档后，先请求管理器返回一局可用的游戏。旧局仍由窗口的 ctx 持有。
        auto loaded = saves.loadGame(slot, cfg, rng, bus, err);
        if (!loaded) return false;
        evQueue_.clear();
        evCur_ = nullptr;
        // F17.08  只有成功才执行这里。先清掉指向旧局事件的记录，再移交新局的所有权，旧局随之析构。
        ctx = std::move(loaded);
        msgLog_.clear();
        mkFeedback_.clear();
        repActive_ = false;
        ending_ = nullptr;
        endingPage_ = 0;
        endAfterRep_ = false;
        sc = SC_CAMPUS;
        syncBgmToLocation();
        // F17.09  读到期末自动档时直接判定结局。此时费用已经入账，重复执行周结算会再扣一次。
        if (ctx->hasEnded()) {
            decideEnding(); // 自动档已结算，不能再次扣款或进入第 19 周
        } else if (slot == SaveManager::kAutoSlot) {
            for (const auto* ev : ctx->events->fixedForWeek(ctx->time->week(), *ctx))
                evQueue_.push_back(ev);
            popNextEvent();
        }
        return true;
    }

    bool saveGame(int slot, std::string& err) {
        if (!ctx) {
            err = "当前没有进行中的游戏";
            return false;
        }
        return saves.saveGame(slot, *ctx, err);
    }

    std::string performAction(std::unique_ptr<ICommand> cmd, const char* successSound = "click") {
        GameContext* c = ctx.get();
        // F04.01  没有对局、没有命令或正显示模态内容时，窗口不会提交行动。
        if (!c || !cmd || modalActive()) return {};
        // 把命令交给处理行动的公共函数。
        ActionOutcome out = Session::runAction(*c, *cmd);
        // 记下游戏规则返回的反馈文字。
        // F04.09  窗口把结果存入最后反馈和消息日志，再根据成功与否播音效。之后还会检查成就及周报。
        c->lastFeedback = out.result.msg;
        pushMsg(out.result.msg); // R3：消息日志
        // 成功播放相应声音，失败播放错误提示音。
        audio::play(out.result.ok ? successSound : "error");
        // F14.08  把得到的事件暂存到队列。社交时先让玩家看完人物回复，其他页面可以接着取队首事件。
        if (out.event) evQueue_.push_back(out.event);
        checkBankruptcy();
        // F16.01  遍历这次新获得的成就，把名称加进反馈和消息日志。已解锁项目不会反复弹出。
        for (const auto& name : c->checkAchievements()) {
            c->lastFeedback += "\n🏆 成就解锁：" + name;
            pushMsg("🏆 成就解锁：" + name);
            audio::play("achieve");
        }
        if (out.weekAdvanced) requestEndWeek();
        // F08.04  行动完成后按最新地点同步音乐。昏迷回宿舍同样可以通过这个入口切换曲目。
        syncBgmToLocation(); // 移动/昏迷回宿舍等地点变化 → 换地点主题
        stockNoticeSfx();    // R19：熔断/爆仓/快讯音效
        // 先让玩家读到本次回应。退出社交页时再显示由本次行动触发的随机事件。
        if (sc != SC_SOCIAL) popNextEvent();
        return c->lastFeedback;
    }

    void checkBankruptcy() {
        GameContext* c = ctx.get();
        if (!c || endingActive()) return;
        if (c->hasEnded() && !c->time->isSemesterOver()) {
            decideEnding();
            repActive_ = false;
            evQueue_.clear();
            evCur_ = nullptr;
        }
    }

    void decideEnding() {
        GameContext* c = ctx.get();
        if (!c || endingActive()) return;
        // F16.07  进入结局时才请裁判读取当前对局，返回的是结局配置中某一项的指针。
        ending_ = EndingJudge::judge(*c);
        endingPage_ = 0;
        resetScroll();
        audio::play("faint");
    }

    // [8] 快进到周日结算：剩余天数逐日睡过，然后周结算
    void finishWeekNow() {
        GameContext* c = ctx.get();
        if (!c || modalActive() || c->time->isSemesterOver()) return;
        audio::play("sleep");
        WeekSettlement::skipRemainingDays(*c);
        checkBankruptcy();
        if (!endingActive()) requestEndWeek();
    }

    void requestEndWeek() {
        GameContext* c = ctx.get();
        if (!c || endingActive()) return;
        // F12.01  用当前对局建立一次结算对象。runAndSave 返回的数据保存在 rep_，翻页和重绘直接复用。
        rep_ = WeekSettlement(*c).runAndSave(saves);
        repActive_ = true;
        resetScroll();
        audio::play("settle");
        if (c->hasEnded()) {
            endAfterRep_ = true; // 周报关闭后进入结局
        } else {
            for (const GameEvent* ev : c->events->fixedForWeek(c->time->week(), *c))
                evQueue_.push_back(ev);
        }
    }

    void popNextEvent() {
        if (evCur_ || !ctx || repActive_ || endingActive()) return;
        if (!evQueue_.empty()) {
            evCur_ = evQueue_.front();
            resetScroll();
            evQueue_.pop_front();
            evResolved_ = false;
            evResult_.clear();
            audio::play("event");
        }
    }

    void closeEvent() {
        resetScroll();
        evCur_ = nullptr;
        popNextEvent();
    }

    void backToTitle() {
        ctx.reset();
        evQueue_.clear();
        evCur_ = nullptr;
        repActive_ = false;
        ending_ = nullptr;
        endingPage_ = 0;
        endAfterRep_ = false;
        sc = SC_TITLE;
        audio::switchTrack("campus");
        audio::play("open");
    }

    // F02.01  进入社交页时准备本轮菜单。之后的鼠标悬停只需重新绘制这份菜单。
    void enterSocial() {
        soChoice_.clear();
        soFeedback_.clear();
        // 进入社交页时调用 open。把抽到的题保存起来，后面只读取。
        social_ = SocialMenu::open(*ctx);
    }

    // ---- 炒股按钮（镜像 StockScreen） ----
    bool stockBuy(int yuan) {
        GameContext* c = ctx.get();
        if (!c) return false;
        // F20.01  窗口直接调用虚拟行情对象的 buy，取回结果后更新反馈和日志。这里没有调用商品市场的 buy。
        TradeResult r = c->stock->buy(*c, yuan);
        stFeedback_ = r.ok ? r.msg : "买入失败：" + r.msg;
        pushMsg(stFeedback_);
        audio::play(r.ok ? (yuan >= 5000 ? "bigbuy" : "buy") : "error");
        if (r.ok) stockNoticeSfx();
        checkBankruptcy();
        return r.ok;
    }
    void stockSell() {
        GameContext* c = ctx.get();
        if (!c) return;
        // F20.05  清空持仓走 sellAll。界面只读取返回信息并播放提示音，份数变化由规则对象处理。
        TradeResult r = c->stock->sellAll(*c);
        stFeedback_ = r.msg;
        pushMsg(r.msg);
        audio::play(r.ok ? (r.amount > 0 ? "coin" : "sell") : "error");
        checkBankruptcy();
    }
    void stockCycleLev() {
        GameContext* c = ctx.get();
        if (!c) return;
        const auto r = c->stock->cycleLeverage();
        stFeedback_ = r.msg;
        audio::play("click");
    }
    void stockLearn() {
        stFeedback_ = performAction(std::make_unique<LearnStockCommand>(), "study");
    }
    void stockCaffeine() {
        GameContext* c = ctx.get();
        if (!c) return;
        ActionOutcome out = Session::runAction(*c, CaffeineCommand());
        stFeedback_ = out.result.msg;
        pushMsg(out.result.msg);
        audio::play(out.result.ok ? "up" : "error");
        for (const auto& name : c->checkAchievements()) {
            stFeedback_ += "\n🏆 成就解锁：" + name;
            audio::play("achieve");
        }
    }

    // R19：股市系统提示 → 专属音效（爆仓/熔断/追保/快讯）
    void stockNoticeSfx() {
        if (!ctx) return;
        const std::string& n = ctx->stock->notice();
        if (n.find("爆仓") != std::string::npos) audio::play("liquidate");
        else if (n.find("熔断") != std::string::npos) audio::play("breaker");
        else if (n.find("追保") != std::string::npos) audio::play("margin");
        else if (n.find("盘前快讯") != std::string::npos) audio::play("news");
    }

    // R14：自定义金额买入
    void stockBuyCustom() {
        if (inputStr_.empty()) {
            stFeedback_ = "先在金额框里输入数字（回车也可以直接买入）。";
            return;
        }
        const int yuan = strutil::parseInt(inputStr_).value_or(0);
        if (yuan <= 0) {
            stFeedback_ = "金额要是正整数。";
            return;
        }
        if (!stockBuy(yuan)) return;
        inputActive_ = false;
        inputStr_.clear();
    }

    void marketTrade(int row, MarketSide side, std::optional<int> quantity) {
        if (!ctx) return;
        // 市场按配置顺序展示所有行，滚动只改变可见区域。点击时只需取商品编号。
        const auto& goods = ctx->config.goods();
        // 超出范围时直接返回。下标必须从 0 到商品总数减 1。
        if (row < 0 || row >= static_cast<int>(goods.size())) return;
        // 把选中商品的编号、买卖方向和数量装进一个命令。创建命令时不会扣钱。
        // F06.02  用配置顺序把行号换成商品编号。命令只保存方向、编号和可选数量，执行时再查价格。
        auto cmd = std::make_unique<MarketTradeCommand>(side, goods[row].id, quantity);
        // 现在才交给公共的行动入口执行。界面只接收本次结果和反馈。
        mkFeedback_ = performAction(std::move(cmd), side == MarketSide::Buy ? "buy" : "coin");
    }
};

// ============================================================
// 绘制
// ============================================================
static GuiApp* g_app = nullptr;
static SceneTextures scenes;
// E07  天  把场景图和校徽分开画
// 按地点编号读取贴图并缓存。背景资源缺失时用底色代替，校徽单独绘制在角落。
// 自测  比较宿舍和图书馆的背景，指出校徽的定位依据。
static void drawBackdrop(Canvas& cv) {
    // 先选一个场景编号。已有对局时读取玩家所在地点。
    // F24.02  从对局取得地点编号。标题页还没有对局时使用西门，找不到对应图片就画底色。
    const std::string id = g_app->ctx ? g_app->ctx->locationId : "westgate";
    // 用这个编号查找并绘制背景。感叹号表示要检查有没有画失败。
    if (!scenes.draw(cv.dc,id,ui::kW,ui::kH))
        // 若没画出来，就用准备好的底色填满画面。
        cv.fill(RECT{0,0,ui::kW,ui::kH},kPal[C_BG]);
}
static std::vector<ui::Btn> g_btns;
static HWND g_hwnd = nullptr;
static HDC g_memDC = nullptr;
static HBITMAP g_memBmp = nullptr;
static HFONT g_fS, g_fM, g_fL, g_fXL, g_wordmark;
static bool g_frameDirty = true;

static void invalidate() {
    g_frameDirty = true;
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

// 屏幕通用页眉/提示
static void drawTopBar(Canvas& cv) {
    const GameContext& c = *g_app->ctx;
    const auto& clock = *c.time;
    const auto& p = *c.player;
    cv.fill({0,0,kW,66}, kPal[C_PANEL]);
    cv.fill({0,64,kW,66}, kPal[C_BORDER]);
    auto stat = [&](int x, int w, const std::wstring& label, const std::wstring& value, int tone) {
        cv.text(x,6,label,kPal[C_DIM],cv.fS);
        cv.fit({x,22,x+w-8,60},value,kPal[tone],cv.fL);
        cv.fill({x+w,15,x+w+1,50},kPal[C_BORDER]);
    };
    stat(24,142,L"现金",toW(fmtMoney(p.wallet().get())),C_GOLD);
    const bool late = clock.hour() >= 22;
    const std::string date = "第 " + std::to_string(clock.week()) + " 周   " + clock.dayName() +
                             "   " + clock.weatherName();
    stat(188,180,toW(date),toW(clock.clockText()) + (late ? L"  该休息了" : L""),late ? C_RED : C_TEXT);
    const int now = p.energy().get(), full = p.energy().max();
    const int tint = now < 20 ? C_RED : (now < 50 ? C_GOLD : C_GREEN);
    cv.text(390,7,now < 20 ? L"体力告急" : L"体力",kPal[tint],cv.fS);
    cv.fit({456,4,550,28},std::to_wstring(now)+L" / "+std::to_wstring(full),kPal[C_TEXT],cv.fS,DT_RIGHT);
    for (int i=0;i<16;++i) {
        const int left = 390+i*10;
        cv.fill({left,36,left+8,48},full>0 && i*full<now*16 ? kPal[tint] : kPal[C_BORDER]);
    }
    stat(578,76,L"平时分",std::to_wstring(p.studyScore()),C_CYAN);
    stat(677,67,L"股力",std::to_wstring(p.stockSkill()),C_TEXT);
    stat(765,94,L"背包",std::to_wstring(p.inventory().usedSlots())+L"/"+std::to_wstring(p.inventory().capacity()),C_TEXT);
    const std::string sound = audio::muted() ? "静音  M" : "音量 "+std::to_string(audio::volume())+"/4  M";
    cv.button(878,15,103,34,sound,B_C_MUTE);
}

static void drawFeedback(Canvas& cv, int x, int y, int maxW, const std::string& fb, int lines) {
    int n = 0;
    for (const auto& w : cv.wrap(toW(fb), maxW, cv.fM)) {
        if (n >= lines) break;
        cv.text(x, y + n * 22, w, kPal[ui::C_CYAN], cv.fM);
        ++n;
    }
}

static void drawTitle(Canvas& cv) {
    scenes.draw(cv.dc,"title",kW,kH);
    // F24.03  标题页的校徽有独立坐标。调整角落位置时只动这里的右边界和顶部，无需替换场景背景。
    scenes.drawLogo(cv.dc,kW-35,32);
    cv.fill({62,86,108,89},kPal[C_GOLD]);
    cv.text(122,74,L"校  园  浮  生  录",kPal[C_GOLD],cv.fL);
    cv.text(60,123,L"黄埔江上又一人",RGB(12,22,39),g_wordmark);
    cv.text(58,119,L"黄埔江上又一人",kPal[C_WHITE],g_wordmark);
    cv.text(64,212,L"别人向东追日出，你向西赶日落。",kPal[C_TITLE],cv.fM);
    cv.text(64,244,L"三千元生活费，十八周校园生意。",kPal[C_TEXT],cv.fM);
    cv.button(64,326,265,58,"新学期开始",B_TITLE_NEW);
    cv.button(64,397,265,50,"读取存档",B_TITLE_LOAD);
    cv.button(64,459,265,50,"玩法说明",B_TITLE_HELP);
    cv.button(64,521,265,50,"退出游戏",B_TITLE_EXIT);
    cv.text(66,634,L"v1.3.0    /    校园经营与模拟交易",kPal[C_DIM],cv.fS);
}

// 12×12 双层像素图标。每个图标沿用按钮的命中范围和键盘入口。
static void actionIcon(Canvas& cv, int x, int y, int code, COLORREF accent) {
    static const char* const art[][12] = {
        {"....++++....","...++++++...","..++****++..","..+**..**+..","..+**..**+..","..++****++..","...++++++...","....++++....",".....++.....","..**....**..",".**......**.",".**********."},
        {"..********..",".*++++++++*.",".*++**++***.","*+++**++**++","*+++**++**++",".++..++..++.","..*......*..","..*.*++*.*..","..*.*++*.*..","..*.****.*..",".**********.","............"},
        {"....****....","...*....*...","...*....*...",".**********.","*++++++++++*","*++++++++++*","*****..*****","*+++****+++*","*++++**++++*","*++++++++++*",".**********.","............"},
        {"............",".****..****.","*++++**++++*","*++++**++++*","*+**+**+**+*","*++++**++++*","*+**+**+**+*","*++++**++++*","*++++**++++*",".****++****.",".....**.....","............"},
        {"............",".++++++++...","++++++++++..","++......++..","++.*.*.*++..","++......++.*",".+++++++++.*","..++.......*","..+..******.","........**..",".........*..","............"},
        {"....+++.....","..++++...*..",".++++...***.",".+++.....*..","+++.........","+++.........","++++.......+","+++++.....++",".+++++...+++",".++++++++++.","..++++++++..","....++++...."}
    };
    const auto& tile=art[code-B_C_MOVE];
    for (int j=0;j<12;++j) for (int i=0;i<12 && tile[j][i];++i) {
        const char pixel=tile[j][i];
        if (pixel!='.') cv.fill({x+i*2,y+j*2,x+i*2+2,y+j*2+2}, pixel=='*' ? kPal[C_WHITE] : accent);
    }
}

static void drawCampus(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    // R16：动态窗口标题（随周数/地点变化）
    {
        const LocationDef* locT = c->config.location(c->locationId);
        std::string wt = "《黄埔江上又一人》· 第" + std::to_string(c->time->week()) + "周 · " +
                         (locT ? locT->name : c->locationId) +
                         " — 校园经营版 v1.3.0";
        static std::wstring lastTitle;
        if (lastTitle != toW(wt)) {
            lastTitle = toW(wt);
            if (g_hwnd) SetWindowTextW(g_hwnd, lastTitle.c_str());
        }
    }


    const LocationDef* loc = c->config.location(c->locationId);
    const auto& b = c->config.balance();
    scenes.draw(cv.dc,"campus/"+c->locationId,kW,314,0,66);
    cv.fill({0,380,kW,kH},kPal[C_BG]);
    cv.textN(30,281,loc ? loc->name : c->locationId,kPal[C_WHITE],cv.fXL);
    cv.fill({30,329,68,332},kPal[C_GOLD]);
    cv.fit({30,336,671,373},toW(loc ? loc->desc : ""),kPal[C_TEXT],cv.fM);
    cv.fit({672,336,972,373},L"学期目标  "+toW(fmtMoney(b.targetMoney))+L"  /  不挂科",kPal[C_TITLE],cv.fM,DT_RIGHT);

    cv.fill({0,380,kW,481},kPal[C_PANEL]);
    cv.fill({497,397,498,466},kPal[C_BORDER]);
    cv.text(28,390,L"室友情报",kPal[C_GOLD],cv.fM);
    cv.text(520,390,L"最近动态",kPal[C_CYAN],cv.fM);
    int row=0;
    for (auto rumor:c->rumors) {
        if (row>=2) break;
        if (rumor.find("【室友情报】")==0) rumor.erase(0,std::string("【室友情报】").size());
        cv.fit({28,417+row*24,483,441+row*24},toW(rumor),kPal[C_TEXT],cv.fS);
        ++row;
    }
    if (!row) cv.text(28,421,L"本周还没有新消息。",kPal[C_DIM],cv.fM);
    const std::string recent = app.msgLog_.empty() ? "按 1 选择地点，按 L 查看完整行动记录。" : app.msgLog_.back();
    row=0;
    for (const auto& line:cv.wrap(toW(recent),447,cv.fM)) {
        cv.text(520,417+row*24,line,kPal[C_TEXT],cv.fM);
        if (++row==2) break;
    }

    const auto act = [&](int code,const std::wstring& name,const std::wstring& sub,int color) {
        const int i=code-B_C_MOVE, x=26+159*i;
        cv.button(x,495,150,78,"",code);
        actionIcon(cv,x+15,509,code,kPal[color]);
        cv.fit({x+50,502,x+127,539},name,kPal[C_WHITE],cv.fL);
        cv.text(x+130,501,std::to_wstring(i+1),kPal[C_DIM],cv.fS);
        cv.fit({x+14,540,x+144,566},sub,kPal[C_DIM],cv.fS);
    };
    auto cost=[](int h,int v) {return std::to_wstring(h)+L" 小时  "+std::to_wstring(v)+L" 体力";};
    act(B_C_MOVE,L"移动",cost(b.moveHours,b.moveStamina+(c->time->weather()?b.rainMoveStaminaExtra:0)),C_CYAN);
    act(B_C_MARKET,L"市场",L"每次成交 1 小时",C_GOLD);
    act(B_C_WORK,L"打工",std::to_wstring(b.workHours)+L" 小时班",C_RED);
    act(B_C_STUDY,L"学习",cost(b.studyHours,b.studyStamina),C_GREEN);
    const auto* npc=loc ? c->config.npc(loc->npcId) : nullptr;
    act(B_C_SOCIAL,L"社交",npc ? toW(npc->name) : L"查看好友去向",C_MAGENTA);
    act(B_C_SLEEP,L"睡觉",c->locationId=="dorm" ? L"睡到次日 8 点" : L"回宿舍后可用",C_GOLD);

    cv.button(26,585,150,44,"背包    7",B_C_INV);
    cv.button(185,585,150,44,"快进到周日   8",B_C_FINISH);
    cv.button(344,585,150,44,"存档    9",B_C_SAVE);
    cv.button(503,585,150,44,"读档    0",B_C_LOAD);
    cv.button(662,585,150,44,"炒股    X",B_C_STOCK,0,true,C_BTN_HOVER);
    cv.button(821,585,150,44,"成就    A",B_C_ACH);
    cv.fill({0,644,kW,700},kPal[C_PANEL]);
    cv.text(27,662,L"凌晨 2 点前记得休息，周日结束后自动存档。",kPal[C_DIM],cv.fS);
    cv.button(565,654,128,36,"消息日志  L",B_C_LOG);
    cv.button(704,654,128,36,"玩法说明  H",B_C_HELP);
    cv.button(843,654,128,36,"回到标题  Q",B_C_TITLE);
}

template <class Draw>
// E08  天  让市场列表滚动后仍能选对商品
// 页面把可见行换成实际商品位置。交易命令使用稳定编号，地点页面按选中的目标调用移动逻辑。
// 自测  滚到下一屏再选第一行，对照商品名称和实际成交记录。
static void drawScrollable(Canvas& cv, const RECT& area, int contentHeight, Draw draw) {
    GuiApp& app = *g_app;
    const int height = area.bottom - area.top;
    app.scrollPage_ = std::max(1, height - 32);
    // F23.02  用内容高度减可见高度得到最大滚动量。内容很短时取零，避免向相反方向滚动。
    app.scrollLimit_ = std::max(0, contentHeight - height);
    // F23.03  把旧偏移限制在新的合法区间。换到短列表后不会继续停在一片空白处。
    app.scrollOffset_ = std::clamp(app.scrollOffset_, 0, app.scrollLimit_);
    const int state = SaveDC(cv.dc);
    if (!state) return;
    // F23.04  暂时限制画笔的可见范围，再从顶部减去滚动偏移。超出矩形的正文不会盖到按钮上。
    IntersectClipRect(cv.dc, area.left, area.top, area.right, area.bottom);
    draw(area.top - app.scrollOffset_);
    // F23.05  恢复绘图状态。若忘记恢复，后面画在矩形外的返回按钮也会被裁掉。
    RestoreDC(cv.dc, state);
}

static std::vector<std::wstring> wrapLines(Canvas& cv, const std::vector<std::string>& source,
                                           int width, HFONT font) {
    std::vector<std::wstring> lines;
    for (const auto& item : source) {
        const auto wrapped = cv.wrap(toW(item), width, font);
        lines.insert(lines.end(), wrapped.begin(), wrapped.end());
    }
    return lines;
}

static void drawScrollText(Canvas& cv, const RECT& area, const std::vector<std::wstring>& lines,
                           HFONT font, COLORREF color, int lineHeight) {
    drawScrollable(cv, area, static_cast<int>(lines.size()) * lineHeight, [&](int y) {
        for (const auto& line : lines) {
            cv.text(area.left, y, line, color, font);
            y += lineHeight;
        }
    });
}

static void drawScrollButtons(Canvas& cv, int right, int y) {
    const GuiApp& app = *g_app;
    if (!app.scrollLimit_) return;
    cv.button(right - 200, y, 94, 40, "向上翻阅", B_SCROLL, -1, app.scrollOffset_ > 0);
    cv.button(right - 94, y, 94, 40, "向下翻阅", B_SCROLL, 1, app.scrollOffset_ < app.scrollLimit_);
}

static void drawListFooter(Canvas& cv, bool canEnterCode = false) {
    cv.panel(RECT{28, 636, ui::kW - 28, ui::kH - 8});
    cv.button(40, 648, 160, 40, "返回 (ESC)", B_BACK);
    if (canEnterCode) cv.button(212, 648, 160, 40, "输入暗码 (F8)", B_ACH_CODE);
    drawScrollButtons(cv, ui::kW - 40, 648);
}

static void scrollContent(int delta) {
    GuiApp& app = *g_app;
    const int offset = std::clamp(app.scrollOffset_ + delta, 0, app.scrollLimit_);
    if (offset == app.scrollOffset_) return;
    app.scrollOffset_ = offset;
    invalidate();
}

static void drawTravel(Canvas& cv) {
    GameContext* c = g_app->ctx.get();
    drawTopBar(cv);
    const auto& b=c->config.balance();
    const bool rain=c->time->weather()==1;
    cv.text(30,85,L"校园地点",kPal[C_TITLE],cv.fL);
    cv.fit({200,79,970,119},toW(std::string(rain ? "雨天出行" : "晴天出行")+
        "    "+std::to_string(b.moveHours)+" 小时    "+
        std::to_string(b.moveStamina+(rain?b.rainMoveStaminaExtra:0))+" 体力"),kPal[C_TEXT],cv.fM,DT_RIGHT);
    const auto& locations = c->config.locations();
    const int rows=(static_cast<int>(locations.size())+2)/3;
    drawScrollable(cv,{28,130,972,622},rows*248-10,[&](int top) {
        int i=0;
        for (const auto& l:locations) {
            const int x=28+(i%3)*320,y=top+(i/3)*248;
            const bool here=l.id==c->locationId;
            cv.button(x,y,304,238,"",B_TRAVEL_LOC,i,!here);
            scenes.draw(cv.dc,"postcard/"+l.id,300,132,x+2,y+2);
            if (here) cv.outline({x,y,x+304,y+238},kPal[C_GOLD]);
            cv.textN(x+14,y+143,l.name,kPal[here?C_GOLD:C_WHITE],cv.fL);
            cv.fit({x+187,y+144,x+290,y+172},here ? L"当前地点" : L"按 "+std::to_wstring(i+1)+L" 前往",
                   kPal[here?C_GOLD:C_CYAN],cv.fS,DT_RIGHT);
            int lineNo=0;
            for (const auto& line:cv.wrap(toW(l.desc),276,cv.fS)) {
                cv.text(x+14,y+177+lineNo*18,line,kPal[C_DIM],cv.fS);
                if (++lineNo==3) break;
            }
            ++i;
        }
    });
    drawListFooter(cv);
}

// 市场与背包按商品 ID 共用相同的小图标。未知商品仍显示完整名称。
static void itemIcon(Canvas& cv, int x, int y, const std::string& id, int scale=2) {
    struct Sprite { const char* key; int tone; const char* rows[10]; };
    static const Sprite tiles[] = {
        {"used_book",C_CYAN,{".+++++++..",".+*****++.",".+*++++++.",".+*+***++.",".+*++++++.",".+*++++++.",".+*++++++.",".++++++++.",".*******..","..+++++++."}},
        {"kaoyan_notes",C_YELLOW,{".*.*.*.*..","+++++++++.","*+*+*+*++.","+*******+.",".*+++++*+.","*******+..",".*+++***+.","*******+..",".*******+.","..+++++++."}},
        {"print_credit",C_CYAN,{"..******..","..*++++*..","..******..",".++++++++.","++++++++++","+++++++**+","++......++","..******..","..*++++*..","..******.."}},
        {"coffee_ticket",C_GOLD,{"...+..+...","..+..+....","...+..+...","********..","*++++++***","*++++++*.*","*++++++***",".*++++*...","..****....","+++++++++."}},
        {"milk_tea",C_MAGENTA,{"......**..",".....**...","..******..",".++++++++.","..*++++*..","..*++++*..","..*+*++*..","..*++*+*..","...*+**...","...****..."}},
        {"snack_box",C_GOLD,{"...****...","..*++++*..",".*++++++*.","****++****","+++****+++","++++**++++","++++**++++","++++**++++",".+++**++..","..******.."}},
        {"umbrella",C_RED,{"....*.....","...++++...","..++**++..",".+++**+++.","++++**++++","++.+**+.++","....*.....","....*.....","..*.*.....","...*......"}},
        {"powerbank",C_GREEN,{"...****...","..++++++..","..+****+..","..+++*++..","..++*+++..","..+****+..","..+++*++..","..++*+++..","..++++++..","..+***++.."}},
        {"cable",C_CYAN,{"..***.....","..*+*.....","..+++..**.","..+++..**.","...+..++++","...+..++++","...+...+..","...+...+..","...+...+..","....+++..."}},
        {"badge",C_GOLD,{"...++++...","..+****+..",".+**++**+.",".+*++++*+.",".+**++**+.","..+****+..","...++++...","..**..**..","..**..**..",".**....**."}},
        {"show_ticket",C_MAGENTA,{"..........",".++++++++.","++****+*++","++*+++*+++","..*+++*+..","++*+++*+++","++****+*++",".++++++++.","..........",".........."}},
        {"bike",C_CYAN,{"......***.","..**..+...","...+..+...","..++++++..","..+.++.+..",".**+.++**.","*.+*++*.+*","*++*..*++*","*..*..*..*",".**....**."}},
        {"locked",C_DIM,{"...++++...","..+....+..","..+....+..","..+....+..",".++++++++.",".+++..+++.",".+++..+++.",".++++++++.",".++++++++.",".........."}}
    };
    for (const auto& tile:tiles) if (id==tile.key) {
        for(int j=0;j<10;++j) for(int i=0;i<10;++i) {
            const char pixel=tile.rows[j][i];
            const int l=x+i*scale,top=y+j*scale;
            if (pixel!='.') cv.fill({l,top,l+scale,top+scale},kPal[pixel=='*'?C_WHITE:tile.tone]);
        }
        return;
    }
}

// F05.09  界面拿到列表后画行和操作按钮。浏览列表时不会消耗额度，实际购买要等到提交命令。
static void drawMarket(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    // 先画页面顶部的信息栏。
    drawTopBar(cv);
    // 用玩家当前的地点编号，查找这个地点的资料。
    const LocationDef* loc = c->config.location(c->locationId);
    // 有地点资料就用名字。找不到时用编号代替。
    std::string head = "市场 · " + (loc ? loc->name : c->locationId);
    // 把刚刚拼好的标题写到画面上。
    cv.textN(28, 84, head, kPal[ui::C_TITLE], cv.fL);
    // 每日特惠提示
    // 继续检查今天有没有特惠。
    if (c->market->hasSpecial()) {
        const GoodsDef* g = c->config.goods(c->market->specialGoods());
        const LocationDef* sl = c->config.location(c->market->specialLoc());
        if (g && sl) {
            // 把特惠地点和商品名字放到提示文字里。
            std::string sp = "今日特惠：" + sl->name + " × " + g->name + " 75 折！";
            cv.textN(ui::kW - 360, 92, sp, kPal[ui::C_GOLD], cv.fM);
        }
    }
    // 表头
    cv.fill({32,120,968,150},RGB(33,63,80));
    int y = 126;
    int x = 40;
    cv.text(x, y, L"商品", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 130, y, L"买价", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 220, y, L"卖价", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 310, y, L"持有", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 380, y, L"可买", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 425, y, L"库存", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 473, y, L"趋势", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 518, y, L"备注", kPal[ui::C_DIM], cv.fS);
    const auto listings = c->trade->listings(*c);
    const int tableBottom = 560;
    drawScrollable(cv, RECT{32, y + 24, 968, tableBottom}, static_cast<int>(listings.size()) * 34, [&](int y) {
        int row = 0;
        for (const auto& li : listings) {
            RECT rowBg{32, y, ui::kW - 32, y + 34};
            cv.fill(rowBg, row % 2 ? RGB(15,32,49) : RGB(23,45,65));
            bool special = c->market->isSpecial(c->locationId, li.goods->id);
            if (special) cv.fill(rowBg, RGB(60, 50, 26));
            itemIcon(cv,x,y+7,li.goods->id);
            cv.fit({x+28,y,x+127,y+34},toW(li.goods->name),kPal[C_TEXT],cv.fM);
            if (li.canBuy)
                cv.textN(x + 130, y + 8, std::to_string(li.buyPrice), kPal[ui::C_GREEN], cv.fM);
            else
                cv.text(x + 130, y + 8, L"—", kPal[ui::C_DIM], cv.fM);
            cv.textN(x + 220, y + 8, std::to_string(li.sellPrice), kPal[ui::C_YELLOW], cv.fM);
            const Inventory::Item* item = c->player->inventory().find(li.goods->id);
            const int held = item ? item->qty : 0;
            if (held > 0 && item) {
                // R1：持有 + 浮动盈亏（按本地卖价 - 加权均价）
                const double raw = (static_cast<double>(li.sellPrice) - item->avgCost) * held;
                const long long diff = static_cast<long long>(raw >= 0 ? raw + 0.5 : raw - 0.5);
                const std::string heldStr = std::to_string(held) + "(" + (diff >= 0 ? "+" : "") +
                                            std::to_string(diff) + ")";
                cv.fit({x+303,y,x+377,y+34},toW(heldStr),
                         diff >= 0 ? kPal[ui::C_GREEN] : kPal[ui::C_RED], cv.fM);
            } else {
                cv.text(x + 310, y + 8, L"0", kPal[ui::C_DIM], cv.fM);
            }
            if (li.canBuy) {
                cv.textN(x + 380, y + 8, std::to_string(li.quotaLeft), kPal[ui::C_TEXT], cv.fM);
                cv.textN(x + 425, y + 8, std::to_string(li.stockLeft), kPal[ui::C_TEXT], cv.fM);
            } else {
                cv.text(x + 380, y + 8, L"—", kPal[ui::C_DIM], cv.fM);
                cv.text(x + 425, y + 8, L"—", kPal[ui::C_DIM], cv.fM);
            }
            std::string arrow = c->market->trendArrow(c->locationId, li.goods->id);
            const bool up = arrow == "▲";
            cv.textN(x + 473, y + 8, arrow.empty() ? "─" : arrow,
                     up ? kPal[ui::C_UP] : (arrow.empty() ? kPal[ui::C_DIM] : kPal[ui::C_DOWN]), cv.fM);
            std::string note;
            if (!li.canBuy) note = "仅可卖出";
            else if (li.stockLeft == 0) note = "暂时售罄";
            else if (li.quotaLeft == 0) note = "今日限购完";
            else if (special) note = "★特惠";
            cv.textN(x + 518, y + 8, note, special ? kPal[ui::C_GOLD] : kPal[ui::C_DIM], cv.fS);
            // 操作按钮
            // 按钮借用刚画的这一行报价。按下按钮后，交易系统仍会重新检查。
            const bool canBuy = c->trade->maxBuyQuantity(*c, li) > 0;
            cv.button(x + 600, y + 4, 60, 26, "买 1", B_MK_BUY1, row, canBuy);
            cv.button(x + 666, y + 4, 60, 26, "买满", B_MK_BUY_MAX, row, canBuy);
            cv.button(x + 732, y + 4, 66, 26, "卖 1", B_MK_SELL1, row, held > 0);
            cv.button(x + 804, y + 4, 66, 26, "卖完", B_MK_SELL_ALL, row, held > 0);
            y += 34;
            ++row;
        }
    });
    drawFeedback(cv, 32, tableBottom + 10, ui::kW - 80, app.mkFeedback_, 3);
    drawListFooter(cv);
}

// E09  天  鼠标和键盘共用社交菜单
// 进入页面时只抽一次题并检查礼物。选择时按屏幕编号生成聊天或送礼命令，实际消耗交给命令执行。
// 自测  背包只有一张咖啡券，区分打开菜单、选中礼物、执行成功三个时刻。
static void drawInventory(Canvas& cv) {
    GameContext* c = g_app->ctx.get();
    drawTopBar(cv);
    cv.textN(28, 84, "背包 · " + std::to_string(c->player->inventory().usedSlots()) + "/" +
             std::to_string(c->player->inventory().capacity()) + " 格",
             kPal[ui::C_TITLE], cv.fL);
    int y = 136;
    if (c->player->inventory().empty()) {
        cv.text(40, y, L"背包空空如也。", kPal[ui::C_DIM], cv.fM);
    } else {
        cv.text(40, y, L"商品", kPal[ui::C_DIM], cv.fS);
        cv.text(180, y, L"数量", kPal[ui::C_DIM], cv.fS);
        cv.text(280, y, L"均价", kPal[ui::C_DIM], cv.fS);
        cv.text(380, y, L"本地卖价", kPal[ui::C_DIM], cv.fS);
        cv.text(500, y, L"浮动盈亏", kPal[ui::C_DIM], cv.fS);
        const auto& items = c->player->inventory().items();
        drawScrollable(cv, RECT{32, y + 26, 968, 624}, static_cast<int>(items.size()) * 32, [&](int y) {
            int row = 0;
            for (const auto& item : items) {
                const GoodsDef* g = c->config.goods(item.goodsId);
                if (!g) continue;
                RECT rowBg{32, y, ui::kW - 32, y + 32};
                cv.fill(rowBg, row % 2 ? RGB(15,32,49) : RGB(23,45,65));
                itemIcon(cv,40,y+6,g->id);
                cv.fit({68,y,177,y+32},toW(g->name),kPal[C_TEXT],cv.fM);
                cv.textN(180, y + 6, "x" + std::to_string(item.qty), kPal[ui::C_TEXT], cv.fM);
                cv.textN(280, y + 6, std::to_string(static_cast<int>(item.avgCost)),
                         kPal[ui::C_TEXT], cv.fM);
                int sellHere = c->trade->sellUnitPrice(*c, c->locationId, item.goodsId);
                cv.textN(380, y + 6, std::to_string(sellHere), kPal[ui::C_YELLOW], cv.fM);
                long long diff = static_cast<long long>(sellHere) * item.qty -
                                 static_cast<long long>(item.avgCost) * item.qty;
                cv.textN(500, y + 6, (diff >= 0 ? "+" : "") + std::to_string(diff),
                         diff >= 0 ? kPal[ui::C_GREEN] : kPal[ui::C_RED], cv.fM);
                y += 32;
                ++row;
            }
        });
    }
    drawListFooter(cv);
}

static void drawSocial(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    const auto& menu = app.social_;
    const auto* npc = menu.npc;
    // 没有同学，或话题没有选项时，先显示去哪儿找人的提示。
    if (!npc || menu.topic.choices.empty()) {
        cv.panel({86,150,914,510});
        // 画出“去哪里找他们？”这句标题。
        cv.text(124,184,L"去哪里找他们？",kPal[C_TITLE],cv.fXL);
        auto friendAt = [&](int y, const wchar_t* place, const wchar_t* hint) {
            cv.text(124,y,place,kPal[C_CYAN],cv.fM);
            cv.text(300,y,hint,kPal[C_TEXT],cv.fM);
        };
        // 显示宿舍里的阿灿。
        friendAt(260,L"宿舍",L"阿灿在整理二手群里的消息。");
        // 显示图书馆里的陈默。
        friendAt(309,L"图书馆",L"陈默一般坐在窗边自习。");
        // 显示大学生活动中心的罗露西。
        friendAt(358,L"大学生活动中心",L"罗露西正在准备下一场演出。");
        // 给玩家一个选择地点的按钮。
        cv.button(124,428,210,46,"选择地点（1）",B_C_MOVE);
        cv.button(355,428,200,46,"回到校园（Esc）",B_BACK);
        return;
    }
    cv.panel({28,96,972,608});
    const bool portrait = scenes.draw(cv.dc,"story/"+npc->id,392,510,29,97);
    const int left = portrait ? 452 : 60;
    const int width = 942-left;
    cv.textN(left,112,npc->name,kPal[C_TITLE],cv.fXL);
    // 最后的 true 表示预告。在这里看见“学长的资料柜”，还没有执行选项，也没有打折。
    const auto* story = c->events->npcStory(*c, npc->id, true);
    std::string storyHint = "两段故事都聊完了";
    if (story) {
        storyHint = story->name + "  ·  好感 " + std::to_string(story->minAffinity);
        if (story->firstWeek > 1)
            storyHint += "  ·  第 " + std::to_string(story->firstWeek) + "–" +
                         std::to_string(story->lastWeek) + " 周";
        if (c->time->week() > story->lastWeek) storyHint = "本学期已错过「" + story->name + "」";
    }
    // 把故事和好感要求写在人物名字的右边。
    cv.fit({left+174,114,942,149},toW(storyHint),kPal[C_CYAN],cv.fM,DT_RIGHT);
    if (npc) cv.fit({left,161,947,190},toW(npc->intro),kPal[C_TEXT],cv.fM);
    const int affinity = c->npcs->affinity(npc->id);
    cv.textN(left,204,"好感  "+std::to_string(affinity),kPal[C_MAGENTA],cv.fM);
    cv.bar(left+90,212,122,9,std::clamp(affinity/100.0,0.0,1.0),kPal[C_MAGENTA]);
    const auto& b=c->config.balance();
    const auto* gift = menu.gift;
    if (app.soFeedback_.empty()) {
        cv.fit({left+220,198,942,231},L"聊天  "+std::to_wstring(b.socialHours)+L" 小时    "+
               std::to_wstring(b.socialStamina)+L" 体力",kPal[C_DIM],cv.fM,DT_RIGHT);
    }
    cv.fill({left,241,942,242},kPal[C_BORDER]);
    int y=258;
    for (const auto& line : cv.wrap(toW(menu.topic.prompt),width,cv.fM)) {
        if (y>=306) break;
        cv.text(left,y,line,kPal[C_CYAN],cv.fM);
        y+=24;
    }
    if (!app.soFeedback_.empty()) {
        cv.fit({left,319,942,351},toW(app.soChoice_),kPal[C_DIM],cv.fM);
        const auto pos = app.soFeedback_.find('\n');
        const auto lines = cv.wrap(toW(app.soFeedback_.substr(0,pos)),width,cv.fM);
        const auto details = pos==std::string::npos ? std::vector<std::wstring>{} :
                             cv.wrap(toW(app.soFeedback_.substr(pos+1)),width,cv.fM);
        const int height=static_cast<int>(lines.size()+details.size())*25+14;
        drawScrollable(cv,{left,365,942,532},height,[&](int top) {
            for (const auto& line:lines) {
                cv.text(left,top,line,kPal[C_TITLE],cv.fM);
                top+=25;
            }
            top+=14;
            for (const auto& line:details) {
                cv.text(left,top,line,kPal[C_TEXT],cv.fM);
                top+=25;
            }
        });
        cv.button(left,548,206,44,app.evQueue_.empty() ? "回到校园（Enter）" : "继续剧情（Enter）",B_BACK);
        drawScrollButtons(cv,942,551);
        return;
    }
    y=320;
    int i=0;
    for (const auto& opt : menu.topic.choices) {
        cv.button(left,y,width,50,std::to_string(i+1)+"   "+opt.text,B_SO_OPT,i+1);
        y+=59;
        ++i;
    }
    if (gift && menu.hasGift) {
        // F01.01  画出第四个按钮，把参数 4 交给社交菜单。此时只显示礼物名称和预计消耗。
        cv.button(left,y,width,45,"4   送「"+gift->name+"」   1 小时 · 3 体力",B_SO_OPT,4);
    } else if (gift) {
        cv.fit({left,y,942,y+42},toW("带上「"+gift->name+"」，就能送一份小礼物。"),kPal[C_DIM],cv.fS);
    }
    const bool birthday = c->time->week()==NpcSystem::birthWeek(npc->id);
    const bool tired = c->npcs->socializedToday(npc->id,c->time->week(),c->time->day());
    std::wstring hint;
    if (tired) hint=L"今天已聊过或送过礼，好感变化减半。";
    if (birthday) hint+=L"生日周，聊天好感变化翻倍。";
    if (!hint.empty()) cv.fit({left,551,942,592},hint,kPal[C_GOLD],cv.fS);
    cv.button(28,ui::kH-52,160,40,"返回 (Esc)",B_BACK);
}

// R17：十字光标需要的全局鼠标坐标（WM_MOUSEMOVE 更新）
static POINT g_mousePos{-1, -1};
static constexpr RECT kStockChart{28, 80, 648, 390};
static constexpr RECT kCrosshairArea{kStockChart.left, kStockChart.top + 52,
                                    kStockChart.right - 57, kStockChart.bottom - 11};

// E10  天  把只读行情交给绘图工具
// 读取历史记录的开、高、低、收和成交量，按可见区域换算位置。光标和缩放只改变显示。
// 自测  缩放前后选同一条记录，核对显示数据没有变化。
static void drawStock(Canvas& cv) {
    // 取得当前游戏，后面从这局里读取行情。
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    // 市场对象保存当前行情。
    auto& market = *c->stock;
    const auto& balance = c->config.balance();
    const int cash = c->player->wallet().get();
    // 当前页面请绘图函数画图表。
    // F19.05  将图表区域、显示条数、鼠标位置和行情对象交给绘制函数。可在这里对照更新前后的 bars 数量。
    drawStockChart(cv, kStockChart, market, app.chartBars_, kCrosshairArea, g_mousePos);

    cv.panel(RECT{662,80,972,390});
    int y=90;
    auto row = [&](const std::string& label, const std::string& value, int color=C_TEXT) {
        cv.textN(676,y,label,kPal[C_DIM],cv.fS);
        cv.fit({770,y-2,958,y+18},toW(value),kPal[color],cv.fS,DT_RIGHT);
        y+=22;
    };
    // 读出已持有的数量和显示选项。
    row("我的持仓", std::to_string(market.shares())+" 股   ×"+std::to_string(market.leverage()),C_TITLE);
    // 读取市值和平均成本。画面只负责显示。
    row("市值 / 均价",fmtPrice(market.positionValue())+" / "+fmtPrice(market.avgCost()));
    row("净值 / 本金",fmtPrice(market.equity())+" / "+fmtPrice(market.principal()));
    const double gain=market.equity()-market.principal();
    row("持仓收益率", market.principal() > 0 ? fmtPrice(100 * gain / market.principal()) + "%" : "空仓",
        market.shares() == 0 || gain == 0 ? C_DIM : gain > 0 ? C_UP : C_DOWN);
    row("融资 / 周息","¥"+std::to_string(market.loan())+" / ¥"+std::to_string(market.weeklyInterest(market.loan())));
    row("持有时长",std::to_string(market.holdBars())+" 根 K 线");
    row("已完成交易",std::to_string(market.wins())+" 胜  "+std::to_string(market.losses())+" 负");
    row("已实现盈亏", fmtMoney(market.realizedTotal()), market.realizedTotal()<0?C_DOWN:C_UP);
    row("累计税费","¥"+std::to_string(market.totalFees()));
    const int skill=c->player->stockSkill();
    row("股力 "+std::to_string(skill),skill>=balance.stockSkillInsider ? "已解锁消息研判" :
        skill>=balance.stockIndicatorSkill2 ? "已解锁主力动向" :
        skill>=balance.stockIndicatorSkill1 ? "已解锁趋势指标" : "学习可解锁趋势指标",C_CYAN);
    const int risk=market.marginCallLevel();
    if (risk) row("保证金",risk==2?"净值低于本金的 35%":"净值低于本金的 60%",C_RED);
    if (market.circuitBreakerBars()) row("熔断冷静期",std::to_string(market.circuitBreakerBars())+" 根 K 线",C_YELLOW);

    cv.panel(RECT{662,402,972,687});
    cv.textN(676,413,"下单试算",kPal[C_TITLE],cv.fL);
    const int amount = app.inputStr_.empty() && !app.inputActive_ ? 100 : strutil::parseInt(app.inputStr_).value_or(0);
    const auto q=market.quoteBuy(amount);
    const std::string principal = app.inputActive_ && app.inputStr_.empty()
        ? "待输入" : "¥" + std::to_string(amount);
    cv.textN(676,451,"本笔本金 "+principal+"  ·  杠杆 ×"+std::to_string(market.leverage()),kPal[C_TEXT],cv.fM);
    for (int i=0;i<3;++i) {
        const int percent=std::array<int,3>{10,25,50}[i];
        cv.button(676+96*i,479,90,30,std::to_string(percent)+"%",B_ST_PERCENT,percent,cash>0);
    }
    if (amount == 0 || !q.shares || q.tooLarge) {
        const char* reason = amount == 0 ? "输入本金开始试算" :
                             q.tooLarge ? "金额超过单笔上限" : "这笔本金不足一股";
        cv.textN(676,525,reason,kPal[C_YELLOW],cv.fM);
    } else {
        cv.textN(676,521,"预计 "+std::to_string(q.shares)+" 股  ·  扣款 ¥"+std::to_string(q.cash),
                 kPal[q.cash>cash ? C_RED : C_TEXT],cv.fM);
        cv.textN(676,551,"含佣金 ¥"+std::to_string(q.commission)+"  ·  融资 ¥"+std::to_string(q.loan),kPal[C_DIM],cv.fS);
        const auto sale = market.quoteSale(q.shares, std::round(market.price() * (100 + app.scenario_)) / 100);
        const long long pnl = sale.proceeds - q.loan - q.cash;
        cv.textN(676,575,"卖出税费 " + fmtMoney(sale.commission + sale.stamp) +
                 "  ·  首周利息 " + fmtMoney(market.weeklyInterest(q.loan)), kPal[C_DIM], cv.fS);
        const char* warning = q.cash > cash ? "现金不足，需预留佣金" :
            c->player->energy().get() < balance.staminaStockCost ? "体力不足，暂时无法买入" : nullptr;
        if (warning) cv.textN(676,606,warning,kPal[C_YELLOW],cv.fM);
        else cv.textN(676,606,"周内卖出净盈亏  " + fmtMoney(pnl), kPal[pnl>=0?C_UP:C_DOWN],cv.fM);
    }
    cv.button(676,643,282,31,"模拟涨跌 "+std::to_string(app.scenario_)+"%  ·  切换",B_ST_SCENARIO);
    const int bw=146, bh=37, gap=10;
    int bx=28, by=402;
    const bool canUseQuickTrade = !app.inputActive_;
    cv.button(bx, by, bw, bh, "买入 100", B_ST_B1, 0, canUseQuickTrade);
    cv.button(bx + (bw + gap), by, bw, bh, "买入 1000", B_ST_B10, 0, canUseQuickTrade);
    cv.button(bx + 2 * (bw + gap), by, bw, bh, "最大买入", B_ST_BALL, 0, canUseQuickTrade);
    cv.button(bx + 3 * (bw + gap), by, bw, bh, "清仓", B_ST_SELL, 0, canUseQuickTrade && market.shares() > 0);
    by += bh + gap;
    std::string lev = "杠杆 ×" + std::to_string(market.leverage()) + (market.shares() > 0 ? "  持仓中" : "  切换");
    cv.button(bx, by, bw, bh, lev, B_ST_LEV, 0, market.shares() == 0);
    cv.button(bx + (bw + gap), by, bw, bh,
              "学股市 (-" + std::to_string(c->config.balance().learnStockStaminaCost) + "体力)",
              B_ST_LEARN);
    cv.button(bx + 2 * (bw + gap), by, bw, bh,
              "喝咖啡 (+" + std::to_string(c->config.balance().caffeineStamina) + "体力)",
              B_ST_CAFF);
    cv.button(bx + 3 * (bw + gap), by, bw, bh,
              "K 线 x" + std::to_string(app.chartBars_) + " (8切换)", B_ST_BARS);
    by += bh + gap;
    // R14：自定义金额输入框 + 操作按钮
    {
        RECT ib{bx, by, bx + 2 * (bw + gap) + bw, by + bh};
        cv.fill(ib, app.inputActive_ ? RGB(40, 52, 76) : RGB(26, 30, 42));
        HBRUSH frb = CreateSolidBrush(app.inputActive_ ? kPal[ui::C_CYAN] : kPal[ui::C_BORDER]);
        FrameRect(cv.dc, &ib, frb);
        DeleteObject(frb);
        const std::string shown = app.inputStr_.empty() && !app.inputActive_
                                      ? "点击输入自定义金额…"
                                      : "本金 ¥" + (app.inputStr_.empty() ? "_" : app.inputStr_) +
                                            (app.inputActive_ ? "｜回车提交，Esc 取消" : "");
        if (cv.btns) cv.btns->push_back({ib,L"",B_ST_FOCUS});
        cv.textN(bx + 12, by + 8, shown, kPal[ui::C_WHITE], cv.fM);
        cv.button(bx + 3 * (bw + gap), by, bw, bh,
                  app.inputActive_ ? "取消输入 (ESC)" : "输入金额 (9)", B_ST_INPUT);
    }
    by += bh + gap;
    cv.button(bx, by, bw, bh, "退格", B_ST_BACKSPACE, 0, app.inputActive_ && !app.inputStr_.empty());
    cv.button(bx + (bw + gap), by, bw, bh, "清空", B_ST_CLEAR, 0, app.inputActive_ && !app.inputStr_.empty());
    cv.button(bx + 2 * (bw + gap), by, bw, bh,
              "买入 ¥" + (app.inputStr_.empty() ? "…" : app.inputStr_),
              B_ST_BUYCUSTOM, 0, !app.inputStr_.empty());
    cv.button(bx + 3 * (bw + gap), by, bw, bh, "返回 (ESC)", B_BACK);
    cv.panel(RECT{28,592,648,687});
    drawFeedback(cv,40,600,595,app.stFeedback_,2);
    if (!market.notice().empty())
        for (const auto& line : cv.wrap(toW(market.notice()),594,cv.fS)) {
            cv.text(40,654,line,kPal[C_YELLOW],cv.fS);
            break;
        }
}

// E11  天  让操作区避开长文本
// 存档、成就和帮助各自绘制列表与底部操作区。长内容按页面空间换行或翻页。
// 自测  查看最后一条成就，核对说明与返回按钮没有重叠。
static void drawSaveload(Canvas& cv) {
    GuiApp& app = *g_app;
    if (app.ctx) drawTopBar(cv); // 标题页读档时没有对局，跳过 HUD
    cv.textN(28, 84, app.saveMode_ ? "保存进度" : "读取进度", kPal[ui::C_TITLE], cv.fL);
    int y = 130;
    for (const auto& s : app.saves.listSlots(&app.cfg)) {
        std::string label = (s.slot == SaveManager::kAutoSlot ? "[自动档] " : "[槽位 " +
                             std::to_string(s.slot) + "] ") +
                            (s.exists ? s.summary : "（空）");
        const bool writable = !app.saveMode_ || s.slot != SaveManager::kAutoSlot;
        if (!writable) label += "  （仅供读取）";
        cv.button(28, y, 880, 44, label, B_SL_SLOT, s.slot, writable,
                  s.exists ? ui::C_BTN_HOVER : ui::C_BTN);
        // R7：手动槽且已有存档 → 显示删除按钮（自动档保护，不可删）
        if (s.slot != SaveManager::kAutoSlot && s.exists)
            cv.button(916, y, 56, 44, "删", B_SL_DEL, s.slot, true, ui::C_BTN);
        y += 52;
    }
    drawFeedback(cv, 32, y + 8, ui::kW - 80, app.slFeedback_, 2);
    cv.button(28, ui::kH - 52, 160, 40, "返回 (ESC)", B_BACK);
}

static void drawAchievements(Canvas& cv) {
    GuiApp& app = *g_app;
    const auto& c = *app.ctx;
    // 取出全部成就的清单。
    const auto& achievements = c.config.achievements();
    // 数一数已经解锁的成就。
    const int got = c.unlockedAchievementCount();
    drawTopBar(cv);
    // 把已解锁的数字写到标题上。
    cv.textN(28, 84, "成就 · 已解锁 " + std::to_string(got) + "/" +
             std::to_string(achievements.size()), kPal[C_TITLE], cv.fL);
    // 计算所占比例。清单是空的就用 0，避免用 0 做除数。
    // F16.06  成就总数为零时比例取零。有数据时把分子转成小数，避免整数除法把进度截成零。
    const double ratio = achievements.empty() ? 0.0 : static_cast<double>(got) / achievements.size();
    // 用刚算好的比例画进度条。
    cv.bar(28, 118, 260, 12, ratio, kPal[C_GOLD]);
    const std::string status = app.achievementCodeActive_ || app.achievementFeedback_.empty()
        ? "解锁后可以查看描述和获取条件。"
        : app.achievementFeedback_;
    cv.textN(28, 140, status, kPal[C_DIM], cv.fS);

    struct Card {
        const AchievementDef* def;
        bool unlocked;
        int height;
        std::vector<std::wstring> desc, hint;
    };
    std::vector<Card> cards;
    std::vector<int> rowHeights;
    for (const auto& a : achievements) {
        Card card{&a, c.flags->has("ach_" + a.id), 141, {}, {}};
        if (card.unlocked) {
            card.desc = cv.wrap(toW(a.desc),274,cv.fM);
            card.hint = cv.wrap(toW(a.hint),274,cv.fS);
            card.height = std::max(141,70+static_cast<int>(card.desc.size())*22+
                                        static_cast<int>(card.hint.size())*18);
        }
        if (cards.size()%3==0) rowHeights.push_back(0);
        rowHeights.back()=std::max(rowHeights.back(),card.height);
        cards.push_back(std::move(card));
    }
    int contentHeight=0;
    for (int h:rowHeights) contentHeight+=h+10;
    // F23.01  成就页只把指定矩形交给滚动区。内容可以比矩形更高，但底部留给固定操作。
    drawScrollable(cv,{28,170,kW-28,624},contentHeight,[&](int y) {
        for (size_t i=0;i<cards.size();++i) {
            const auto& card=cards[i];
            const int x=28+320*static_cast<int>(i%3), height=rowHeights[i/3];
            cv.panel({x,y,x+304,y+height});
            if (card.unlocked) {
                itemIcon(cv,x+15,y+14,"badge",3);
                cv.textN(x+58,y+14,card.def->name,kPal[C_TITLE],cv.fL);
                int lineY=y+56;
                for (const auto& line:card.desc) {
                    cv.text(x+15,lineY,line,kPal[C_TEXT],cv.fM);
                    lineY+=22;
                }
                for (const auto& line:card.hint) {
                    cv.text(x+15,lineY,line,kPal[C_DIM],cv.fS);
                    lineY+=18;
                }
            } else {
                itemIcon(cv,x+137,y+height/2-35,"locked",3);
                cv.fit({x+10,y+height/2+5,x+294,y+height/2+39},toW(card.def->name),kPal[C_DIM],cv.fM,DT_CENTER);
            }
            if (i%3==2) y+=height+10;
        }
    });
    // F23.06  正文绘制结束，再单独画固定底栏。市场、背包和帮助也复用底栏。
    drawListFooter(cv, true);
}

static void drawAchievementCode(Canvas& cv) {
    const GuiApp& app = *g_app;
    cv.btns->clear();
    cv.panel(RECT{210, 225, 790, 466});
    cv.textN(234, 246, "输入成就暗码", kPal[C_TITLE], cv.fL);
    cv.panel(RECT{234, 294, 766, 343});
    cv.textN(250, 306, app.achievementCode_.empty() ? "输入暗码…" : app.achievementCode_, kPal[C_TEXT], cv.fM);
    const std::string hint = app.achievementFeedback_.empty() ? "回车兑换，Esc 取消。" : app.achievementFeedback_;
    cv.textN(234, 354, hint, kPal[C_DIM], cv.fM);
    cv.button(234, 400, 234, 42, "兑换", B_ACH_REDEEM);
    cv.button(532, 400, 234, 42, "取消", B_ACH_CANCEL);
}

static void drawLog(Canvas& cv) {
    // R3：消息日志屏（最新在上）
    GuiApp& app = *g_app;
    if (app.ctx) drawTopBar(cv);
    cv.textN(28, 84, "消息日志（最近 30 条，最新在上）", kPal[ui::C_TITLE], cv.fL);
    std::vector<std::string> messages(app.msgLog_.rbegin(), app.msgLog_.rend());
    if (messages.empty()) messages.emplace_back("还没有行动记录。");
    constexpr int rowHeight = 24;
    const auto lines = wrapLines(cv, messages, ui::kW - 100, cv.fM);
    drawScrollable(cv, RECT{28, 126, ui::kW - 28, 582}, static_cast<int>(lines.size()) * rowHeight, [&](int y) {
        int n = 0;
        for (const auto& line : lines) {
            cv.fill(RECT{28, y, ui::kW - 28, y + rowHeight}, n % 2 ? RGB(24, 28, 38) : RGB(28, 32, 44));
            cv.text(40, y + 2, line, kPal[n == 0 ? C_CYAN : C_TEXT], cv.fM);
            y += rowHeight;
            ++n;
        }
    });
    // R11：统计页脚 —— 收入构成 + 成就数
    if (g_app->ctx) {
        GameContext* c = g_app->ctx.get();
        const int achGot = c->unlockedAchievementCount();
        const int yStats = ui::kH - 108;
        RECT box{28, yStats, ui::kW - 28, yStats + 48};
        cv.fill(box, RGB(22, 26, 36));
        cv.textN(40, yStats + 6, "学期统计：打工 +" + fmtMoney(static_cast<int>(c->player->incomeWork())) +
                 "（小费 +" + fmtMoney(static_cast<int>(c->player->incomeTip())) + "）· 市场净 " +
                 (c->player->incomeMarketNet() >= 0 ? "+" : "") +
                 fmtMoney(static_cast<int>(c->player->incomeMarketNet())),
                 kPal[ui::C_TEXT], cv.fS);
        cv.textN(40, yStats + 26,
                 std::string("股市 ") + (c->player->incomeStock() >= 0 ? "+" : "") +
                     fmtMoney(static_cast<int>(c->player->incomeStock())) + " · 分红 +" +
                     fmtMoney(static_cast<int>(c->player->incomeDiv())) + " · 成就 " +
                     std::to_string(achGot) + "/" +
                     std::to_string(c->config.achievements().size()),
                 kPal[ui::C_TEXT], cv.fS);
    }
    drawListFooter(cv);
}

static void drawHelp(Canvas& cv) {
    if (g_app->ctx) drawTopBar(cv); // 标题页玩法说明时没有对局，跳过 HUD
    cv.textN(28, 84, "玩法说明", kPal[ui::C_TITLE], cv.fL);
    const std::vector<std::string> lines{
        "· 一学期 16 个教学周 + 第 17、18 周考试周（共 18 周）；每天 8:00 起床，24 小时制。",
        "· 行动按 小时+体力 计费（按钮下有标注）：移动 1h、学习/社交/学股市 2h、打工 8h。",
        "· 24:00 后仍不睡，熬过凌晨 2 点会昏迷 —— 送校医院扣钱并降低体力上限！",
        "· 22:00 后顶部时钟变红，体力低于 20 时显示提醒；F1 帮助 / F2 消息日志 / M 静音 / +− 音量。",
        "· 学习有 10% 概率进入心流（额外 +2 分）；打工 15% 概率收到 ¥20-50 小费。",
        "· 聊天选 1 至 3，按 4 送礼。当天再聊，好感变化减半；生日周聊天，好感变化翻倍。",
        "· 好感到 20、50 会有新话题。阿灿好感到 60 会多带一条消息。好感到 80 的朋友可能回礼。",
        "· 市场每周通胀 5‰（期末约 +8.5%），单次买入满 5 件享 95 折。",
        "· 炒股：涨跌停 ±10%、成交量柱、MA5/10/20 均线、熔断冷静期、盘前跳空快讯、周分红。",
        "· 佣金 0.08% 双边收取，印花税 0.1% 仅卖出收取，两项各最低 ¥5。",
        "· 2 倍杠杆周息 3%，5 倍周息 8%。净值降至本金的 60% 或 35% 时分级提示。",
        "· 成就达标时自动解锁。可在图鉴查看获取条件，使用鼠标滚轮或翻阅按钮浏览。",
        "· 周日结算后自动保存到 0 号槽。读档会继续待选剧情，学期结束后可重看结局。",
        "· 按 9 进入存档页，用 1 至 5 手动保存。覆盖前按回车确认，按 Esc 取消。",
        "· 消息日志按 F2 或 L 打开，底部列出学期收入。",
        "· 炒股页可选择现金仓位，试算 ±5% 的短线盈亏。按 9 输入本金，回车提交。",
    };
    drawScrollText(cv, RECT{40, 130, ui::kW - 40, 624},
                   wrapLines(cv, lines, ui::kW - 80, cv.fM), cv.fM, kPal[C_TEXT], 30);
    drawListFooter(cv);
}

// E12  天  按顺序显示弹窗和结算
// 事件展示问题和选择结果，周报汇总刚结束的一周。期末关闭周报后优先进入结局。
// 自测  读取一号演示档并结束最后一周，检查返回路径。
static void drawEvent(Canvas& cv) {
    GuiApp& app = *g_app;
    const GameEvent* ev = app.evCur_;
    if (!ev) return;
    drawBackdrop(cv);
    std::string story;
    const auto& id=ev->id;
    if (id=="w1_opening") story="opening";
    if (id=="w8_midterm" || id=="seat_war" || id=="senior_trip" || id=="senior_notes") story="senior";
    if (id=="borrow" || id=="bro_talk" || id=="inspection" || id=="secondhand_flood" || id=="radio_dedication") story="roommate";
    if (id=="recruit" || id=="club_fund_missing" || id=="inner_ticket") story="xuejie";
    for (const auto& option:ev->choices)
        if (cv.textW(toW(option.text),cv.fS)>420) story.clear();
    RECT dlg{94,94,906,606};
    if (!story.empty()) dlg={28,94,972,606};
    cv.panel(dlg);
    if (!story.empty() && scenes.draw(cv.dc,"story/"+story,392,510,29,95))
        dlg.left+=399;
    cv.textN(dlg.left+24,dlg.top+25,ev->name,kPal[C_TITLE],cv.fL);
    constexpr int lineHeight = 24;
    const int bodyTop = dlg.top + 85;
    const int reserved = app.evResolved_ ? 60 : 54 * static_cast<int>(ev->choices.size());
    const int bottomLimit = dlg.bottom - 64 - reserved;
    const auto lines = cv.wrap(toW(app.evResolved_ ? app.evResult_ : ev->text),
                               dlg.right - dlg.left - 48, cv.fM);
    const int bodyBottom = std::min(bodyTop + static_cast<int>(lines.size()) * lineHeight, bottomLimit);
    drawScrollText(cv, RECT{dlg.left + 24, bodyTop, dlg.right - 24, bodyBottom},
                   lines, cv.fM, kPal[app.evResolved_ ? C_YELLOW : C_TEXT], lineHeight);
    drawScrollButtons(cv, dlg.right - 24, dlg.bottom - 52);
    int y = std::max<int>(bodyBottom+14,dlg.bottom-55-reserved);
    if (app.evResolved_) {
        cv.button(dlg.left + 24, y, 200, 44, "继续", B_EV_OK);
        return;
    }
    for (std::size_t i = 0; i < ev->choices.size(); ++i) {
        cv.button(dlg.left + 24, y, dlg.right - dlg.left - 48, 44,
                  std::to_string(i + 1) + ". " + ev->choices[i].text, B_EV_CHOICE, static_cast<int>(i));
        y += 54;
    }
}

static void drawReport(Canvas& cv) {
    GuiApp& app = *g_app;
    // 给周报确定一个长方形区域。
    RECT dlg{150, 90, ui::kW - 150, ui::kH - 90};
    // 先把背景画好。
    drawBackdrop(cv);
    // 再把周报面板画在上面。
    cv.panel(dlg);
    // 写周报标题和周数。
    // F12.09  画标题时取 rep_ 中的周数。滚动正文不会再次执行 runAndSave。
    cv.textN(dlg.left + 24, dlg.top + 16, "周日结算 · 第 " + std::to_string(app.rep_.week) + " 周结束",
             kPal[ui::C_TITLE], cv.fL);
    const int yCash = dlg.bottom - 108;
    // 这些行由能滚动的文字区域展示。
    drawScrollText(cv, RECT{dlg.left + 24, dlg.top + 58, dlg.right - 24, yCash - 10},
                   // 按可用宽度把已有的报告文字分成多行。
                   wrapLines(cv, app.rep_.lines, dlg.right - dlg.left - 48, cv.fM),
                   cv.fM, kPal[C_TEXT], 24);
    const std::string delta = "现金：" + fmtMoney(app.rep_.moneyBefore) + " → " +
                              fmtMoney(app.rep_.moneyAfter);
    cv.textN(dlg.left + 24, yCash, delta,
             app.rep_.moneyAfter >= app.rep_.moneyBefore ? kPal[C_GREEN] : kPal[C_RED], cv.fL);
    cv.button(dlg.left + 24, dlg.bottom - 58, 240, 46, app.endAfterRep_ ? "查看结局" : "进入新的一周", B_REP_OK);
    drawScrollButtons(cv, dlg.right - 24, dlg.bottom - 55);
}

static void drawEnding(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    const EndingDef* e = app.ending_;
    drawBackdrop(cv);
    if (app.endingPage_ == 1) {
        scenes.draw(cv.dc,"title",ui::kW,ui::kH);
        cv.fill({64,127,110,130},kPal[C_GOLD]);
        cv.text(64,162,L"重新开局？",kPal[C_TITLE],cv.fXL);
        cv.text(64,234,L"十八周，一本账，一段赶路的日子。",kPal[C_TEXT],cv.fM);
        cv.text(64,270,L"江水向东，你向西。要不要再赶一程？",kPal[C_CYAN],cv.fM);
        cv.button(64,360,326,56,
                  "重新开局（启动资金 ¥" + std::to_string(c->config.balance().startMoney) + "）",
                  B_END_RESTART);
        cv.button(64,430,326,52,"回到标题",B_END_TITLE);
        return;
    }
    // 先确定插画，再绘制唯一的外框。没有对应素材时正文仍能使用整块区域。
    const char* art = e->id=="partner" ? "story/xuejie" :
                      e->id=="steady" ? "ending/westgate" :
                      e->id=="bankrupt" ? "ending/dorm" :
                      e->id=="sudden_death" ? "ending/library" : "story/opening";
    RECT dlg{28,94,972,606};
    cv.panel(dlg);
    if (scenes.draw(cv.dc,art,392,510,29,95)) dlg.left+=399;
    const int left=dlg.left+24, right=dlg.right-24;
    cv.fit({left,dlg.top+17,right,dlg.top+65},toW("结局 · 《"+e->title+"》"),kPal[C_GOLD],cv.fXL);
    const int y=dlg.bottom-240;
    drawScrollText(cv, RECT{left, dlg.top+80, right, y-20},
                   cv.wrap(toW(e->text),right-left,cv.fM),cv.fM,kPal[C_TEXT],26);
    cv.fill({left,y-12,right,y-11},kPal[C_BORDER]);
    const auto goals = GoalTracker{}.snapshot(*c);
    std::string stat1 = "总资产 " + fmtMoney(goals.totalAssets) +
                        "（现金 " + fmtMoney(goals.cash) + " + 库存估值 " +
                        fmtMoney(goals.inventoryValue) + "） · 目标 " + fmtMoney(goals.targetMoney);
    std::string stat2 = "学业成绩 " + std::to_string(goals.studyScore) +
                        (c->flags->has("failed") ? "（挂科）" : "（未挂科）") +
                        " · 交易笔数 " + std::to_string(c->player->ledger().size());
    std::string stat3 = "好感：室友 " + std::to_string(c->npcs->affinity("roommate")) +
                        " · 学长 " + std::to_string(c->npcs->affinity("senior")) +
                        " · 学姐 " + std::to_string(c->npcs->affinity("xuejie"));
    // R10：收入四线构成
    std::string stat4 = "收入构成：打工 +" + fmtMoney(static_cast<int>(c->player->incomeWork())) +
                        "（小费 +" + fmtMoney(static_cast<int>(c->player->incomeTip())) + "）· 市场净 " +
                        (c->player->incomeMarketNet() >= 0 ? "+" : "") +
                        fmtMoney(static_cast<int>(c->player->incomeMarketNet())) +
                        " · 股市 " + std::string(c->player->incomeStock() >= 0 ? "+" : "") +
                        fmtMoney(static_cast<int>(c->player->incomeStock())) +
                        " · 分红 +" + fmtMoney(static_cast<int>(c->player->incomeDiv()));
    cv.fit({left,y,right,y+26},toW(stat1),kPal[C_CYAN],cv.fM);
    cv.fit({left,y+28,right,y+54},toW(stat2),kPal[C_TEXT],cv.fM);
    cv.fit({left,y+56,right,y+82},toW(stat3),kPal[C_TEXT],cv.fM);
    int lineY=y+89;
    for (const auto& line:cv.wrap(toW(stat4),right-left,cv.fS)) {
        cv.text(left,lineY,line,kPal[C_DIM],cv.fS);
        lineY+=18;
    }
    if (c->flags->has("bankrupt")) {
        const auto balance = c->player->wallet().get();
        const auto status = balance < 0 ? "破产清算 · 尚欠 ¥" + std::to_string(-static_cast<long long>(balance))
                                        : std::string("破产清算 · 账本已结清");
        cv.fit({left,y+141,right,y+164},toW(status),kPal[C_RED],cv.fM);
    }
    cv.button(dlg.left + 24, dlg.bottom - 64, 240, 46, "继续", B_END_NEXT);
    drawScrollButtons(cv, dlg.right - 24, dlg.bottom - 61);
}

// R13：确认弹窗（大额交易/删档/快进防误触）
// E06  天  把点击分发给当前页面
// 根据当前画面、弹窗与按钮编号选择处理函数。社交页把数字交给共享菜单，命令有效才提交。
// 自测  追踪送礼按钮到行动入口，说明拖出取消为何不会提交。
static void drawConfirm(Canvas& cv) {
    GuiApp& app = *g_app;
    RECT dlg{220, 226, ui::kW - 220, ui::kH - 206};
    drawBackdrop(cv);
    cv.panel(dlg);
    cv.textN(dlg.left + 24, dlg.top + 20, "请确认操作", kPal[ui::C_GOLD], cv.fL);
    int y = dlg.top + 68;
    for (const auto& w : cv.wrap(toW(app.confirm_.text), dlg.right - dlg.left - 48, cv.fM)) {
        cv.text(dlg.left + 24, y, w, kPal[ui::C_TEXT], cv.fM);
        y += 24;
    }
    const int gap = 16;
    const int width = (dlg.right - dlg.left - 48 - gap) / 2;
    cv.button(dlg.left + 24, y + 16, width, 48, "确认执行", B_CONFIRM_OK);
    cv.button(dlg.left + 24 + width + gap, y + 16, width, 48, "取消", B_CONFIRM_CANCEL);
}

static void drawApp(Canvas& cv) {
    GuiApp& app = *g_app;
    // 准备新画面时先清空旧的可点击区域。
    g_btns.clear();
    app.scrollLimit_ = app.scrollPage_ = 0;
    // 如果结局页生效，就画出结局并立刻结束这次绘制。
    if (app.endingActive()) { drawEnding(cv); return; }
    // 若没有结局页，再检查是否要先画周报。
    if (app.repActive_) { drawReport(cv); return; }
    if (app.evCur_) { drawEvent(cv); return; }
    if (app.confirm_.active) { drawConfirm(cv); return; }

    // 没有这些优先显示的弹窗时，继续绘制普通页面的背景。
    drawBackdrop(cv);
    if (app.sc == SC_TITLE) {
        drawTitle(cv);
        return;
    }
    if (!app.ctx) {
        // 无对局时只允许标题延伸屏（读档/玩法说明），其余回退标题
        if (app.sc == SC_SAVELOAD) { drawSaveload(cv); return; }
        if (app.sc == SC_HELP) { drawHelp(cv); return; }
        drawTitle(cv);
        return;
    }
    switch (app.sc) {
    case SC_CAMPUS:   drawCampus(cv); break;
    case SC_TRAVEL:   drawTravel(cv); break;
    case SC_MARKET:   drawMarket(cv); break;
    case SC_INV:      drawInventory(cv); break;
    case SC_SOCIAL:   drawSocial(cv); break;
    case SC_STOCK:    drawStock(cv); break;
    case SC_SAVELOAD: drawSaveload(cv); break;
    case SC_ACH:
        drawAchievements(cv);
        if (app.achievementCodeActive_) drawAchievementCode(cv);
        break;
    case SC_HELP:     drawHelp(cv); break;
    case SC_LOG:      drawLog(cv); break;
    default:          drawCampus(cv); break;
    }
}

// ============================================================
// 点击分发
// ============================================================
static void doBack() {
    GuiApp& app = *g_app;
    audio::play("open");
    if (app.sc != SC_CAMPUS) app.resetScroll();
    if (app.sc == SC_STOCK) {
        app.inputActive_=false; app.inputStr_.clear(); // 退出炒股屏 → 回到当前地点主题
        if (app.ctx) audio::switchTrack(audio::trackForLocation(app.ctx->locationId));
        else audio::switchTrack("campus");
    }
    if (!app.ctx) { // 无对局（标题延伸屏）→ 回标题
        app.sc = SC_TITLE;
        return;
    }
    if (app.sc == SC_CAMPUS) return; // 主界面不退
    const bool leavingSocial = app.sc == SC_SOCIAL;
    app.sc = SC_CAMPUS;
    if (leavingSocial) app.popNextEvent();
}

// R13：危险操作清单（点击先弹确认）
static bool needsConfirm(int code) {
    return code == B_ST_BALL || code == B_ST_SELL || code == B_SL_DEL || code == B_C_FINISH;
}
static std::string confirmTextFor(int code, int arg) {
    switch (code) {
    case B_ST_BALL: {
        const auto& ctx=*g_app->ctx;
        auto q=ctx.stock->quoteBuy(ctx.stock->maxBuyBudget(ctx.player->wallet().get()));
        return "按可用现金最大买入 " + std::to_string(q.shares) + " 股？\n扣款 ¥" +
            std::to_string(q.cash) + "（含佣金 ¥" + std::to_string(q.commission) + "），融资 ¥" + std::to_string(q.loan);
    }
    case B_ST_SELL: {
        const auto& stock=*g_app->ctx->stock;
        const auto q=stock.quoteSale(stock.shares(),stock.price());
        return "确认清仓 " + std::to_string(stock.shares()) + " 股？\n佣金 ¥" +
            std::to_string(q.commission) + "，印花税 ¥" + std::to_string(q.stamp) +
            "，偿还融资后净回款 ¥" + std::to_string(q.proceeds-stock.loan());
    }
    case B_SL_SLOT:  return "确认覆盖槽位 " + std::to_string(arg) + " 的存档吗？\n取消可保留原进度。";
    case B_SL_DEL:   return "确认删除槽位 " + std::to_string(arg) + " 的存档吗？\n删除后无法恢复。";
    case B_C_FINISH: return "确认快进到周日结算吗？\n剩余天数会逐日睡过（体力回满），本周不再有行动机会。";
    }
    return "确认执行该操作吗？";
}

static void onButtonDirect(int code, int arg); // 前置声明（确认重放用）

static void onButton(int code, int arg) {
    GuiApp& app = *g_app;
    // R13：确认弹窗打开时只接受 确认/取消
    if (app.confirm_.active) {
        if (code == B_CONFIRM_OK) {
            const auto c = app.confirm_;
            app.confirm_.active = false;
            // F21.08  确认后直接分发原操作，绕过已经做过的确认检查。取消只关闭弹窗。
            onButtonDirect(c.code, c.arg); // 重放原始操作（直达，不再拦截）
        } else if (code == B_CONFIRM_CANCEL) {
            app.confirm_.active = false;
            audio::play("open");
        }
        invalidate();
        return;
    }
    if (app.achievementCodeActive_ && code != B_ACH_REDEEM && code != B_ACH_CANCEL) return;
    if (app.sc == SC_STOCK && app.inputActive_ &&
        (code == B_ST_B1 || code == B_ST_B10 || code == B_ST_BALL || code == B_ST_SELL)) return;
    if (app.ctx && code == B_ST_BALL &&
        !app.ctx->stock->maxBuyBudget(app.ctx->player->wallet().get())) {
        app.stFeedback_ = "现金不足以买入一股并支付佣金。";
        invalidate();
        return;
    }
    if (app.ctx && code == B_ST_SELL && !app.ctx->stock->shares()) {
        app.stFeedback_="当前空仓。"; invalidate(); return;
    }
    const bool overwrite = code == B_SL_SLOT && app.saveMode_ && arg > 0 &&
        arg <= SaveManager::kManualSlots && app.saves.listSlots(&app.cfg)[arg].exists;
    // F21.07  需要确认时先存下原编号和参数，打开确认框后立即返回，等待下一次输入。
    if (needsConfirm(code) || overwrite) {
        app.confirm_ = {true, code, arg, confirmTextFor(code, arg)};
        audio::play("open");
        invalidate();
        return;
    }
    onButtonDirect(code, arg);
}

// E06  天  把点击分发给当前页面
// 根据当前画面、弹窗与按钮编号选择处理函数。社交页把数字交给共享菜单，命令有效才提交。
// 自测  追踪送礼按钮到行动入口，说明拖出取消为何不会提交。
static void onButtonDirect(int code, int arg) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    const Screen previousScreen = app.sc;
    // switch 根据点击的按钮编号，找到对应处理步骤。
    switch (code) {
    case B_NONE:
        return;
    // ---- 标题 ----
    case B_TITLE_NEW:   app.newGame(); break;
    case B_TITLE_LOAD:  app.saveMode_ = false; app.slFeedback_.clear(); app.sc = SC_SAVELOAD; break;
    // 点击标题页的帮助按钮后，记下当前应该显示帮助页。
    case B_TITLE_HELP:  app.sc = SC_HELP; break;
    case B_TITLE_EXIT:  app.quit_ = true; PostQuitMessage(0); break;
    // ---- 校园 ----
    case B_C_MOVE:    app.sc = SC_TRAVEL; audio::play("open"); break;
    case B_C_MARKET:  app.sc = SC_MARKET; app.mkFeedback_ = "可买数受当日限购和本地库存限制，库存每日补充。"; audio::play("open"); break;
    case B_C_WORK:    app.performAction(std::make_unique<WorkCommand>()); break;
    case B_C_STUDY:   app.performAction(std::make_unique<StudyCommand>()); break;
    case B_C_SOCIAL:  app.enterSocial(); app.sc = SC_SOCIAL; audio::play("open"); break;
    case B_C_SLEEP:   app.performAction(std::make_unique<SleepCommand>()); break;
    case B_C_INV:     app.sc = SC_INV; audio::play("open"); break;
    case B_C_FINISH:  app.finishWeekNow(); break;
    case B_C_SAVE:    app.saveMode_ = true; app.slFeedback_.clear(); app.sc = SC_SAVELOAD; audio::play("open"); break;
    case B_C_LOAD:    app.saveMode_ = false; app.slFeedback_.clear(); app.sc = SC_SAVELOAD; audio::play("open"); break;
    case B_C_STOCK:
        app.inputActive_ = false;
        app.inputStr_.clear();
        app.scenario_ = 0;
        app.stFeedback_ = GuiApp::kStockIntro;
        app.sc = SC_STOCK;
        audio::switchTrack("stock");
        audio::play("open");
        break;
    case B_C_ACH:
        app.sc = SC_ACH;
        app.achievementFeedback_.clear();
        audio::play("open");
        break;
    case B_ACH_CODE:
        app.achievementCodeActive_ = true;
        app.achievementCode_.clear();
        app.achievementFeedback_.clear();
        break;
    case B_ACH_REDEEM:
        if (app.achievementCodeActive_) {
            // F16.04  兑换是一个单独入口。把输入交给对局进行校验，清空输入框，再按成功与否选择提示。
            const bool accepted = c->redeemAchievementCode(app.achievementCode_);
            app.achievementCode_.clear();
            app.achievementFeedback_ = accepted ? "全部成就已解锁，可通过存档保留。" : "暗码不正确，请重试。";
            app.achievementCodeActive_ = !accepted;
            if (accepted) {
                app.resetScroll();
                app.pushMsg("已通过暗码解锁全部成就。");
            }
            audio::play(accepted ? "achieve" : "error");
        }
        break;
    case B_ACH_CANCEL:
        app.achievementCodeActive_ = false;
        app.achievementCode_.clear();
        app.achievementFeedback_.clear();
        break;
    case B_SCROLL:
        scrollContent(arg * app.scrollPage_);
        break;
    case B_C_HELP:    app.sc = SC_HELP; app.syncBgmToLocation(); audio::play("open"); break;
    case B_C_LOG:     app.sc = SC_LOG; app.syncBgmToLocation(); audio::play("open"); break;
    case B_C_TITLE:   app.backToTitle(); break;
    case B_C_MUTE:    audio::setMuted(!audio::muted()); g_app->saveGuiConfig(); break;
    // ---- 移动 ----
    case B_TRAVEL_LOC: {
        const auto& locs = c->config.locations();
        if (arg >= 0 && arg < static_cast<int>(locs.size())) {
            // F08.01  选中地点后把目标编号交给 MoveCommand。沿这一行向下找，能看到实际游戏使用的移动规则。
            app.performAction(std::make_unique<MoveCommand>(locs[static_cast<std::size_t>(arg)].id));
            app.sc = SC_CAMPUS;
        }
        break;
    }
    // ---- 市场 ----
    case B_MK_BUY1:     app.marketTrade(arg, MarketSide::Buy, 1); break;
    // F06.01  买满传入 nullopt，表示数量还没确定。固定购买一件则传 1，二者共用同一个入口。
    case B_MK_BUY_MAX:  app.marketTrade(arg, MarketSide::Buy, std::nullopt); break;
    case B_MK_SELL1:    app.marketTrade(arg, MarketSide::Sell, 1); break;
    case B_MK_SELL_ALL: app.marketTrade(arg, MarketSide::Sell, std::nullopt); break;
    case B_BACK:     doBack(); break;
    // ---- 社交 ----
    case B_SO_OPT: {
        // F01.02  上一条回复尚在显示时跳过处理，防止连点把同一轮对话提交两次。
        if (app.sc != SC_SOCIAL || !app.soFeedback_.empty()) break;
        // 按钮编号交给共享菜单。选 4 会尝试准备一条送礼命令。
        auto action = app.social_.choose(arg);
        if (!action) break;
        app.soChoice_ = arg == 4 ? "你从背包里拿出了礼物。" :
                                   "你    " + app.social_.topic.choices[arg - 1].text;
        // 把准备好的命令交给 performAction，后面将由 Session 执行。
        // F01.04  std::move 把命令交给 performAction。调用结束后，返回的文字留在 soFeedback_ 供下一帧显示。
        app.soFeedback_ = app.performAction(std::move(action));
        break;
    }
    // ---- 炒股 ----
    case B_ST_B1:    app.stockBuy(100); break;
    case B_ST_B10:   app.stockBuy(1000); break;
    case B_ST_BALL:  app.stockBuy(c->stock->maxBuyBudget(c->player->wallet().get())); break;
    case B_ST_SELL:  app.stockSell(); break;
    case B_ST_LEV:   app.stockCycleLev(); break;
    case B_ST_LEARN: app.stockLearn(); break;
    case B_ST_CAFF:  app.stockCaffeine(); break;
    case B_ST_BARS:
        if (app.chartBars_ == 16) app.chartBars_ = 32;
        else if (app.chartBars_ == 32) app.chartBars_ = 48;
        else if (app.chartBars_ == 48) app.chartBars_ = 96;
        else app.chartBars_ = 16;
        app.saveGuiConfig(); // R6：记住 K 线偏好
        audio::play("click");
        break;
    case B_ST_PERCENT:
        app.inputActive_ = true;
        app.inputStr_ = std::to_string(static_cast<long long>(std::max(0,c->player->wallet().get())) * arg / 100);
        break;
    case B_ST_SCENARIO:
        if (app.scenario_ == 5) app.scenario_ = -5;
        else app.scenario_ += 5;
        break;
    case B_ST_FOCUS:
        app.inputActive_ = true;
        break;
    case B_ST_INPUT: // R14：切换自定义金额输入
        app.inputActive_ = !app.inputActive_;
        app.inputStr_.clear();
        audio::play("open");
        break;
    case B_ST_BACKSPACE: // R14：退格
        if (!app.inputStr_.empty()) app.inputStr_.pop_back();
        audio::play("click");
        break;
    case B_ST_CLEAR: // R14：清空
        app.inputStr_.clear();
        audio::play("click");
        break;
    case B_ST_BUYCUSTOM: // R14：按输入金额买入
        app.stockBuyCustom();
        break;
    case B_SL_DEL: { // R7：删除存档（自动档不可删）
        if (arg == SaveManager::kAutoSlot) break;
        std::string err;
        const bool ok = app.saves.remove(arg, &err);
        app.slFeedback_ = ok ? "已删除槽位 " + std::to_string(arg) + " 的存档" : err;
        audio::play(ok ? "sell" : "error");
        break;
    }
    // ---- 存读档 ----
    case B_SL_SLOT: {
        std::string err;
        if (app.saveMode_) {
            if (arg == SaveManager::kAutoSlot) {
                app.slFeedback_ = "自动档由周结算写入，请选择 1 至 5 号槽位。";
                break;
            }
            const bool saved = app.saveGame(arg, err);
            app.slFeedback_ = saved ? "已保存到槽位 " + std::to_string(arg) : "保存失败: " + err;
            audio::play(saved ? "coin" : "error");
        } else if (app.loadGame(arg, err)) {
            app.slFeedback_.clear();
            audio::play("settle");
        } else {
            app.slFeedback_ = "读档失败: " + err;
            audio::play("error");
        }
        break;
    }
    // ---- 事件 ----
    case B_EV_CHOICE:
        if (app.evCur_ && !app.evResolved_) {
            // F15.01  把当前事件和玩家选中的下标交给 Session，返回的文字放到事件结果页。
            app.evResult_ = Session::applyChoice(*app.ctx, *app.evCur_, arg);
            app.evResolved_ = true;
            app.resetScroll();
            audio::play("click");
        }
        break;
    case B_EV_OK:
        app.closeEvent();
        break;
    // ---- 周报 ----
    case B_REP_OK:
        app.resetScroll();
        app.repActive_ = false;
        if (app.endAfterRep_) {
            app.endAfterRep_ = false;
            app.decideEnding();
        } else {
            app.popNextEvent();
        }
        break;
    // ---- 结局 ----
    case B_END_NEXT:
        app.resetScroll();
        app.endingPage_ = 1;
        break;
    case B_END_RESTART:
        app.newGame();
        break;
    case B_END_TITLE:
        app.backToTitle();
        break;
    default:
        break;
    }
    if (previousScreen != app.sc) app.resetScroll();
    if (previousScreen == SC_SOCIAL && app.sc != SC_SOCIAL && code != B_BACK)
        app.popNextEvent();
    invalidate();
}

// E04  天  区分悬停和点击
// 鼠标位置先换回逻辑坐标，再查有效按钮。普通悬停目标未变时避免重复刷新，图表十字线另外判断。
// 自测  在同一按钮内部移动，确认没有发出行动命令。
// hover 状态存全局（Canvas 每帧重建）
static int g_hoverCode = B_NONE;
static int g_hoverArg = -1;

static Btn pressedButton;
// 传进来的是鼠标位置。buttonAt 的任务是找出这个位置上的按钮。
static Btn buttonAt(POINT p) {
    for (const auto& button : g_btns)
        // 只查有效的按钮。PtInRect 用来问这个点是否落在矩形内。
        if (button.code != B_NONE && PtInRect(&button.rc, p)) return button;
    // 没找到就交回一个空按钮。点空地不会买东西。
    return {};
}

static void updateHover(int px, int py) {
    const POINT pt{px, py};
    const bool chartVisible = g_app && g_app->ctx && g_app->sc == SC_STOCK &&
                              !g_app->modalActive() && !g_app->confirm_.active &&
                              g_app->ctx->stock->bars().size() >= 2;
    const bool crosshairChanged = chartVisible &&
        (pt.x != g_mousePos.x || pt.y != g_mousePos.y) &&
        (PtInRect(&kCrosshairArea, pt) || PtInRect(&kCrosshairArea, g_mousePos));
    g_mousePos = pt;
    const auto hit = buttonAt(pt);
    // code 表示做什么，arg 表示对哪一项做。例如买第一本书和买第二把伞需要分开。
    const int code = hit.code, arg = hit.arg;
    // 比较这次和上次。图表十字线、按钮编号、附带信息中任意一项改变，就要更新。
    // F22.01  比较新旧悬停对象。普通按钮内部移动无需每次刷新，图表十字线的位置变化另算。
    if (crosshairChanged || code != g_hoverCode || arg != g_hoverArg) {
        // 记住新的按钮编号。
        g_hoverCode = code;
        g_hoverArg = arg;
        // 请窗口准备刷新。这里没有执行购买命令。
        invalidate();
    }
}

// ============================================================
// 键盘
// ============================================================
static void onKey(WPARAM vk, bool repeated) {
    GuiApp& app = *g_app;
    if (app.confirm_.active) {
        if (repeated) return; // 确认需要一次新的按键，不能由长按触发。
        if (vk == VK_RETURN || vk == VK_SPACE) onButton(B_CONFIRM_OK, 0);
        else if (vk == VK_ESCAPE) onButton(B_CONFIRM_CANCEL, 0);
        return;
    }
    if (app.achievementCodeActive_) {
        if (vk == VK_ESCAPE && !repeated) onButton(B_ACH_CANCEL, 0);
        else if (vk == VK_RETURN && !repeated) onButton(B_ACH_REDEEM, 0);
        else if (vk == VK_BACK && !app.achievementCode_.empty()) app.achievementCode_.pop_back();
        else if (!repeated && ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) &&
                 app.achievementCode_.size() < 32) app.achievementCode_.push_back(static_cast<char>(vk));
        invalidate();
        return;
    }
    if (vk == VK_PRIOR || vk == VK_NEXT) {
        scrollContent(vk == VK_PRIOR ? -app.scrollPage_ : app.scrollPage_);
        return;
    }
    if (app.sc == SC_ACH && vk == VK_F8 && !repeated && !app.modalActive()) {
        onButton(B_ACH_CODE, 0);
        return;
    }
    if (app.sc == SC_STOCK && app.inputActive_ && !app.modalActive()) {
        // 数字与快捷键在同一条 WM_KEYDOWN 路径分流，唤起输入的 9 不会被写进金额。
        if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) vk = '0' + (vk - VK_NUMPAD0);
        if (vk >= '0' && vk <= '9') {
            if (app.inputStr_.size() < 9) {
                app.inputStr_.push_back(static_cast<char>(vk));
                invalidate();
            }
        } else if (vk == VK_BACK) onButton(B_ST_BACKSPACE, 0);
        else if (!repeated && vk == VK_RETURN) onButton(B_ST_BUYCUSTOM, 0);
        else if (!repeated && vk == VK_ESCAPE) onButton(B_ST_INPUT, 0);
        return;
    }
    if (vk == 'M') { // 静音开关（R6：状态持久化）
        audio::setMuted(!audio::muted());
        app.saveGuiConfig();
        invalidate();
        return;
    }
    if (vk == VK_F1 && app.ctx) { onButton(B_C_HELP, 0); return; } // R14：F1 帮助
    if (vk == VK_F2 && app.ctx) { onButton(B_C_LOG, 0); return; }  // R14：F2 日志
    if (vk == VK_OEM_PLUS || vk == VK_ADD) { // R5：音量 +
        audio::setVolume(audio::volume() + 1);
        app.saveGuiConfig();
        invalidate();
        return;
    }
    if (vk == VK_OEM_MINUS || vk == VK_SUBTRACT) { // R5：音量 -
        audio::setVolume(audio::volume() - 1);
        app.saveGuiConfig();
        invalidate();
        return;
    }
    if (app.endingActive()) {
        if (app.endingPage_ == 0) onButton(B_END_NEXT, 0);
        return;
    }
    if (app.repActive_) {
        if (vk == VK_RETURN || vk == VK_SPACE) onButton(B_REP_OK, 0);
        return;
    }
    if (app.evCur_) {
        if (!app.evResolved_) {
            int idx = -1;
            if (vk >= '1' && vk <= '9') idx = static_cast<int>(vk - '1');
            if (idx >= 0 && app.evCur_ && idx < static_cast<int>(app.evCur_->choices.size()))
                onButton(B_EV_CHOICE, idx);
        } else if (vk == VK_RETURN || vk == VK_SPACE) {
            onButton(B_EV_OK, 0);
        }
        return;
    }
    if (app.sc == SC_TITLE || (app.sc == SC_STOCK && repeated)) return;
    if (vk == VK_ESCAPE) {
        doBack();
        invalidate();
        return;
    }
    if (app.sc == SC_SOCIAL) {
        if (repeated) return;
        if (vk>=VK_NUMPAD1 && vk<=VK_NUMPAD4) vk = vk-VK_NUMPAD1+'1';
        if (!app.soFeedback_.empty()) {
            if (vk==VK_RETURN || vk==VK_SPACE) onButton(B_BACK,0);
        } else if (app.social_.topic.choices.empty()) {
            if (vk=='1') onButton(B_C_MOVE,0);
        } else if (vk>='1' && vk<='4') onButton(B_SO_OPT, static_cast<int>(vk-'0'));
        return;
    }
    if (app.sc == SC_STOCK) { // 快捷键 1-8 与按钮一致（8 = K 线根数，9 = 金额输入）
        int idx = -1;
        if (vk >= '1' && vk <= '8') idx = static_cast<int>(vk - '1');
        const int codes[] = {B_ST_B1, B_ST_B10, B_ST_BALL, B_ST_SELL, B_ST_LEV, B_ST_LEARN, B_ST_CAFF, B_ST_BARS};
        if (idx >= 0) onButton(codes[idx], 0);
        else if (vk == '9' || vk == VK_NUMPAD9) onButton(B_ST_INPUT, 0);
        return;
    }
    if (app.sc == SC_CAMPUS) {
        // 每个快捷键只对应一条按钮命令。鼠标和键盘最后走同一个入口。
        static constexpr struct { WPARAM key; int action; } shortcuts[] = {
            {'1',B_C_MOVE}, {'2',B_C_MARKET}, {'3',B_C_WORK}, {'4',B_C_STUDY},
            {'5',B_C_SOCIAL}, {'6',B_C_SLEEP}, {'7',B_C_INV}, {'8',B_C_FINISH},
            {'9',B_C_SAVE}, {'0',B_C_LOAD}, {'X',B_C_STOCK}, {'A',B_C_ACH},
            {'L',B_C_LOG}, {'H',B_C_HELP}, {'Q',B_C_TITLE}
        };
        for (const auto& item : shortcuts) {
            if (item.key == vk) {
                onButton(item.action, 0);
                break;
            }
        }
        return;
    }
    if (app.sc == SC_TRAVEL && vk >= '1' && vk <= '9') { // R4：编号直达地点
        const auto& locs = app.ctx->config.locations();
        const int idx = static_cast<int>(vk - '1');
        if (idx < static_cast<int>(locs.size())) onButton(B_TRAVEL_LOC, idx);
        return;
    }
    if (app.sc == SC_SAVELOAD && vk >= '0' && vk <= '5') { // R4：数字选槽位
        onButton(B_SL_SLOT, static_cast<int>(vk - '0'));
        return;
    }
}

// ============================================================
// 窗口过程
// ============================================================
// 窗口可拉伸呈现（v1.2.5）：逻辑画面固定 1000×700，按客户区等比缩放 + 黑边居中
static RECT g_viewport{0, 0, ui::kW, ui::kH};
static bool g_trackingMouse = false;

// E02  天  防止按一次执行多次
// 按下时保存按钮，松开时比较位置与参数。转场只混合新旧画面，定时器停止后不再为转场请求刷新。
// 自测  按住读档按钮拖出再松手，随后原地点击一次，比较结果。
// F21.02  窗口缩放后，先把客户区像素转换回游戏的逻辑坐标，才能和画按钮时保存的矩形比较。
static POINT logicalFromClient(int px, int py) {
    if (!PtInRect(&g_viewport, POINT{px, py})) return POINT{-1, -1};
    return POINT{(px - g_viewport.left) * ui::kW / (g_viewport.right - g_viewport.left),
                 (py - g_viewport.top) * ui::kH / (g_viewport.bottom - g_viewport.top)};
}

// 转场只合成缓存画面。定时器不会执行游戏命令，也不会重新结算。
#pragma comment(lib, "msimg32.lib")
// PageMotion 专门管理画面变化。它不买书，也不扣钱。
class PageMotion {
    HDC oldFrame = nullptr, mixed = nullptr;
    HBITMAP oldBitmap = nullptr, mixedBitmap = nullptr;
    ULONGLONG started = 0;
    std::string page;
    bool fading = false;
    RECT focus{};
    static constexpr UINT_PTR timer = 72;
    // 180 毫秒等于 0.18 秒。过渡结束后，无须一直刷新。
    static constexpr int duration = 180;
    void start(bool change) {
        fading = change;
        if (oldFrame && mixed && SetTimer(g_hwnd, timer, 16, nullptr))
            started = GetTickCount64();
    }
public:
    void init(HDC dc) {
        oldBitmap = CreateCompatibleBitmap(dc,kW,kH);
        mixedBitmap = CreateCompatibleBitmap(dc,kW,kH);
        if (!oldBitmap || !mixedBitmap) return;
        oldFrame = CreateCompatibleDC(dc);
        mixed = CreateCompatibleDC(dc);
        if (oldFrame) SelectObject(oldFrame,oldBitmap);
        if (mixed) SelectObject(mixed,mixedBitmap);
    }
    ~PageMotion() {
        if (oldFrame) DeleteDC(oldFrame);
        if (mixed) DeleteDC(mixed);
        if (oldBitmap) DeleteObject(oldBitmap);
        if (mixedBitmap) DeleteObject(mixedBitmap);
    }
    void beforePaint(const GuiApp& app) {
        std::string key = std::to_string(app.sc);
        if (app.evCur_) key += app.evCur_->id + (app.evResolved_ ? "/answer" : "/ask");
        if (app.repActive_) key += "/report";
        if (app.endingActive()) key += "/end";
        if (app.confirm_.active || app.achievementCodeActive_) key += "/dialog";
        // F22.04  用页面和弹窗信息拼出的标识判断是否切页。同页重画直接返回，切页才尝试保留上一帧。
        if (key == page) return;
        if (!page.empty() && oldFrame && BitBlt(oldFrame,0,0,kW,kH,g_memDC,0,0,SRCCOPY))
            start(true);
        page = key;
    }
    void pulse(RECT r) { focus = r; start(false); }
    void tick(WPARAM id) {
        if (id != timer) return;
        if (GetTickCount64() - started >= duration) {
            KillTimer(g_hwnd,timer);
            started = 0;
        }
        InvalidateRect(g_hwnd,nullptr,FALSE);
    }
    HDC frame() const {
        const auto elapsed = GetTickCount64() - started;
        if (!started || elapsed >= duration) return g_memDC;
        BitBlt(mixed,0,0,kW,kH,g_memDC,0,0,SRCCOPY);
        const double remaining = 1.0 - double(elapsed) / duration;
        if (fading) {
            BLENDFUNCTION blend{AC_SRC_OVER,0,BYTE(220 * remaining * remaining),0};
            AlphaBlend(mixed,0,0,kW,kH,oldFrame,0,0,kW,kH,blend);
        } else {
            // 同一页的操作只给原按钮描边。不遮住余额、提示和按钮文字。
            RECT r = focus;
            InflateRect(&r, -1, -1);
            SetDCBrushColor(mixed,RGB(int(65+190*remaining),int(96+115*remaining),122));
            FrameRect(mixed,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            InflateRect(&r,-1,-1);
            FrameRect(mixed,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
        return mixed;
    }
};
static PageMotion motion;

static void presentFrame(HDC target, const RECT& client) {
    if (!g_memDC || IsRectEmpty(&g_viewport)) return;

    // 只给留黑区域补色。游戏画面直接从缓冲区复制，避免客户区先黑一帧。
    const RECT& view = g_viewport;
    const RECT margins[] = {
        {0, 0, client.right, view.top},
        {0, view.bottom, client.right, client.bottom},
        {0, view.top, view.left, view.bottom},
        {view.right, view.top, client.right, view.bottom},
    };
    const auto black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    for (const auto& margin : margins) {
        if (!IsRectEmpty(&margin)) FillRect(target, &margin, black);
    }
    SetStretchBltMode(target, COLORONCOLOR);
    StretchBlt(target, view.left, view.top, view.right - view.left, view.bottom - view.top,
               motion.frame(), 0, 0, ui::kW, ui::kH, SRCCOPY);
}

static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    // F22.02  告诉系统背景已处理，减少先清空窗口、后画游戏之间露出的空白帧。
    case WM_ERASEBKGND:
        // WM_PAINT 会覆盖整个失效区域。
        return 1;
    // Windows 发来一条消息，告诉程序窗口要显示画面。
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        // 先取得本次用来显示的画面区域。
        HDC hdc = BeginPaint(hwnd, &ps);
        // 检查是否准备好了内存画布，以及上面的内容是否需要更新。
        // F22.03  只有内存画布存在且内容标记为待更新时，才重新绘制完整游戏画面。
        if (g_memDC && g_frameDirty) {
            Canvas cv;
            motion.beforePaint(*g_app);
            cv.pressCode = pressedButton.code;
            cv.pressArg = pressedButton.arg;
            cv.dc = g_memDC;
            cv.btns = &g_btns;
            cv.fS = g_fS;
            cv.fM = g_fM;
            cv.fL = g_fL;
            cv.fXL = g_fXL;
            cv.hoverCode = g_hoverCode;
            cv.hoverArg = g_hoverArg;
            // 需要更新时，重新画出游戏内容。
            // F22.05  把各层内容先画到内存画布，完成后清掉待重画标记。屏幕不会看到只画了一半的中间状态。
            drawApp(cv);
            // 画完后标记为暂时不用更新。
            g_frameDirty = false;
        }
        RECT client{};
        GetClientRect(hwnd, &client);
        // 把内存里准备好的画面显示到窗口。这里也可以使用上一次的画面。
        // F22.06  根据客户区显示最终帧。即使这一轮没重画内容，也可以复用已有画面。
        presentFrame(hdc, client);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE: {
        const int width = LOWORD(lp), height = HIWORD(lp);
        const double scale = std::min(width / static_cast<double>(ui::kW),
                                      height / static_cast<double>(ui::kH));
        const int contentWidth = static_cast<int>(ui::kW * scale);
        const int contentHeight = static_cast<int>(ui::kH * scale);
        const int left = (width - contentWidth) / 2;
        const int top = (height - contentHeight) / 2;
        g_viewport = RECT{left, top, left + contentWidth, top + contentHeight};
        // 缩放使用已绘好的逻辑帧，等比映射后的鼠标位置另行更新。
        POINT cursor{};
        if (GetCursorPos(&cursor) && ScreenToClient(hwnd, &cursor)) {
            const auto pos = logicalFromClient(cursor.x, cursor.y);
            updateHover(pos.x, pos.y);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_GETMINMAXINFO: { // 最小可拉到约 500×380 客户区，再小就不给拉了
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        mmi->ptMinTrackSize = POINT{520, 400};
        return 0;
    }
    case WM_LBUTTONDOWN: {
        const POINT p = logicalFromClient(static_cast<short>(LOWORD(lp)),
                                          static_cast<short>(HIWORD(lp)));
        UpdateWindow(hwnd);
        // 按下左键，先把按钮记下来。此时还没有执行它的操作。
        // F21.03  按下时只保存命中的按钮。SetCapture 让鼠标拖出窗口时仍能收到松开消息。
        pressedButton = buttonAt(p);
        if (pressedButton.code != B_NONE) {
            // 就算你把鼠标拖出窗口，程序也要收到松手消息，所以暂时捕获鼠标。
            SetCapture(hwnd);
            updateHover(p.x,p.y);
            invalidate();
            UpdateWindow(hwnd);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (pressedButton.code == B_NONE) return 0;
        const auto p = logicalFromClient(short(LOWORD(lp)), short(HIWORD(lp)));
        // F21.05  松开时先复制最初按下的按钮，再清除全局按压状态并释放捕获，避免按钮一直显示为按下。
        const Btn initial = pressedButton;
        pressedButton = {};
        ReleaseCapture();
        updateHover(p.x, p.y);
        const auto hit = buttonAt(p);
        // 松手时对照动作、商品编号和原矩形。拖到别处松开，下面的命令就不会执行。
        // F21.06  检查编号、参数及松开点是否仍在原矩形内。拖出时不会进入后面的 onButton。
        if (initial.code == hit.code && initial.arg == hit.arg && PtInRect(&initial.rc,p)) {
            motion.pulse(hit.rc);
            audio::play("click");
            // 通过检查才交给 onButton。动画每刷新一次，都不会重复执行这个命令。
            onButton(hit.code,hit.arg);
        }
        invalidate();
        return 0;
    }
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED:
        pressedButton = {};
        if (GetCapture()==hwnd) ReleaseCapture();
        invalidate();
        return 0;
    // 定时器只负责推进画面。请试着找出停止计时的位置。
    case WM_TIMER: {
        motion.tick(wp);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!g_trackingMouse) {
            TRACKMOUSEEVENT event{sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0};
            g_trackingMouse = TrackMouseEvent(&event) != FALSE;
        }
        const POINT p = logicalFromClient(static_cast<short>(LOWORD(lp)),
                                          static_cast<short>(HIWORD(lp)));
        updateHover(p.x, p.y);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (GetCapture()==hwnd) ReleaseCapture();
        if (g_app && !g_app->achievementCodeActive_)
            scrollContent(-GET_WHEEL_DELTA_WPARAM(wp) * 72 / WHEEL_DELTA);
        return 0;
    case WM_MOUSELEAVE:
        g_trackingMouse = false;
        updateHover(-1, -1);
        return 0;
    case WM_KEYDOWN:
        if (GetCapture()==hwnd) ReleaseCapture();
        onKey(wp, (lp & (1L << 30)) != 0);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// 测试使用上面同一套按钮处理函数。另放一份文件，阅读窗口时可以直接跳过。
#include "../tests/WindowChecks.h"

// ============================================================
// WinMain
// ============================================================
// E01  天  找到窗口启动和自测入口
// 程序入口读取启动选项，建立窗口和消息循环。自测入口可单独运行规则与界面流程。
// 自测  分别找到正常启动和自测的分支，辨认它们何时共用逻辑。
static HFONT uiFont(int height, int weight) {
    return CreateFontW(-height, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
}
static void createFonts() {
    g_wordmark = CreateFontW(-60, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                         DEFAULT_PITCH | FF_ROMAN, L"KaiTi");
    g_fS = uiFont(14, FW_NORMAL);
    g_fM = uiFont(17, FW_NORMAL);
    g_fL = uiFont(22, FW_SEMIBOLD);
    g_fXL = uiFont(34, FW_BOLD);
}

// 从 WinMain 开始读 Windows 主窗口版。先记住函数名字就够了。
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nShow) {
    // 默认到 data 文件夹找资料。
    // F03.01  Windows 入口先确定配置目录、种子和自测选项。找不到主配置时还会尝试其他相对位置。
    std::string dataDir = "data";
    std::uint64_t seed = 20260901;
    // 开始时，自动检查开关是关着的。
    bool selftest = false;
    for (int i = 1; i < __argc; ++i) {
        std::string a = __argv[i];
        if (a == "--data" && i + 1 < __argc) dataDir = __argv[++i];
        else if (a == "--seed" && i + 1 < __argc) seed = std::strtoull(__argv[++i], nullptr, 10);
        // 如果启动时特别写了 --selftest，就打开这个开关。
        else if (a == "--selftest") selftest = true;
    }
    // 兼容从 build/ 或 build-gui/ 目录启动：向上找 data/
    namespace fs = std::filesystem;
    std::string saveDir = "saves";
    if (dataDir == "data" && !fs::exists("data/balance.json") && !fs::exists("../data/balance.json")) {
        std::wstring executable(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        if (length && length < executable.size()) {
            executable.resize(length);
            const auto directory = fs::path(executable).parent_path();
            if (fs::exists(directory / "data" / "balance.json")) SetCurrentDirectoryW(directory.c_str());
        }
    }
    if (!fs::exists(dataDir + "/balance.json") && fs::exists("../data/balance.json")) {
        dataDir = "../data";
        saveDir = "../saves";
    }

    // --selftest 会写入多个槽位，使用独立目录避免覆盖真实进度。
    if (selftest) saveDir = "selftest-saves";
    try {
        static GuiApp app(dataDir, saveDir, seed); // 大对象：静态存储期
        g_app = &app;

        if (selftest) return runSelfTest();

        SetProcessDPIAware();
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
        wc.lpszClassName = L"HuangpuSimGui";
        wc.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));      // IDI_APPLICATION
        RegisterClassExW(&wc);

        RECT wr{0, 0, ui::kW, ui::kH};
        AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE); // v1.2.5：恢复可拉伸边框
        g_hwnd = CreateWindowW(wc.lpszClassName,
                               L"《黄埔江上又一人》· 校园浮生录 — 校园经营版 v1.3.0",
                               WS_OVERLAPPEDWINDOW,
                               CW_USEDEFAULT, CW_USEDEFAULT,
                               wr.right - wr.left, wr.bottom - wr.top,
                               nullptr, nullptr, hInst, nullptr);
        if (!g_hwnd) return 2;

        HDC winDc = GetDC(g_hwnd);
        g_memDC = CreateCompatibleDC(winDc);
        g_memBmp = CreateCompatibleBitmap(winDc, ui::kW, ui::kH);
        SelectObject(g_memDC, g_memBmp);
        motion.init(winDc);
        ReleaseDC(g_hwnd, winDc);
        createFonts();

        scenes.load(fs::path(dataDir) / "scenes", ui::kW, ui::kH);
        app.loadGuiConfig();
        audio::init(fs::path(dataDir) / "music");

        ShowWindow(g_hwnd, nShow);
        UpdateWindow(g_hwnd);
        invalidate();

        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (app.quit_) break;
        }
        audio::shutdown();
        DeleteDC(g_memDC);
        DeleteObject(g_memBmp);
        DeleteObject(g_fS);
        DeleteObject(g_fM);
        DeleteObject(g_fL);
        DeleteObject(g_fXL);
        DeleteObject(g_wordmark);
        return 0;
    } catch (const std::exception& e) {
        MessageBoxW(nullptr, toW(std::string("[启动失败] ") + e.what()).c_str(),
                    L"校园浮生录", MB_ICONERROR);
        return 1;
    }
}
