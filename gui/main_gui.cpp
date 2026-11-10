// ============================================================
// [main_gui] SFML 3.1 版 GUI 教学样例（可直接编译运行）
// 核心思想：图形界面只做两件事 —— 读游戏状态、调用公开方法；
// 游戏逻辑层（core/economy/player/...）一行都不用改。
//
// 编译：本目录 CMakeLists.txt（找 SFML 3 + ../protect_s 的源码）
// 运行：huangpu_gui.exe [--data 目录] [--frames N]
//        --frames N：只跑 N 帧后自动退出并截图（冒烟测试用）
// 操作：鼠标点按钮；F5 存档 / F9 读档
// ============================================================
#include <SFML/Graphics.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "actions/Commands.h"
#include "core/ConfigManager.h"
#include "core/EventBus.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "core/Session.h"
#include "core/WeekSettlement.h"
#include "economy/Market.h"
#include "events/EndingJudge.h"
#include "events/EventScheduler.h"
#include "events/GameEvent.h"
#include "player/GoalTracker.h"
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "save/SaveManager.h"
#include "stock/StockSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"

namespace {

// ---------- 0. 小工具 ----------
// SFML 3 的 sf::String(std::string) 按"本地编码"解释（中文 Windows 是 GBK），
// 而源码里的中文是 UTF-8，所以必须 fromUtf8，否则窗口里全是乱码。
sf::String u8(const std::string& s) { return sf::String::fromUtf8(s.begin(), s.end()); }

sf::Text makeText(const sf::Font& font, const std::string& s, unsigned size,
                  sf::Color color = sf::Color::White) {
    sf::Text t(font, u8(s), size);
    t.setFillColor(color);
    return t;
}

std::string money(long long v) { return "￥" + std::to_string(v); }

std::string fmt2(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}

// 游戏里的反馈文本常用 \n 分行（控制台习惯），GUI 单行显示前压成一行
std::string oneLine(std::string s) {
    std::size_t pos = 0;
    while ((pos = s.find('\n', pos)) != std::string::npos) s.replace(pos, 1, "；");
    return s;
}

// ---------- 1. 按钮：矩形 + 文案 + 回调 ----------
struct Button {
    sf::FloatRect rect;
    std::string label;
    std::function<void()> onClick;
};

// ---------- 2. 应用 ----------
class App {
public:
    App(const std::string& dataDir, const std::string& saveDir, bool autoDismiss)
        : config(dataDir), bus(), saves(saveDir), autoDismiss(autoDismiss) {
        const char* fonts[] = {"C:/Windows/Fonts/simhei.ttf", "C:/Windows/Fonts/msyh.ttc",
                               "C:/Windows/Fonts/Deng.ttf"};
        for (const char* path : fonts)
            if (font.openFromFile(path)) { fontLoaded = true; break; }
        window.setFramerateLimit(60);
        newGame();
    }

    void newGame() {
        ctx = std::make_unique<GameContext>(config, rng, bus);
        ctx->initNewGame();
        auto evs = ctx->events->fixedForWeek(1, *ctx);   // 第 1 周固定节点（开学）
        modalEvent = evs.empty() ? nullptr : evs.front();
        ending = nullptr;
        reportLines.clear();
        endedThisSession = false;
    }

    void run(unsigned autoFrames) {
        unsigned frame = 0;
        while (window.isOpen()) {
            handleEvents();
            if (autoDismiss) dismissModals();
            if (ending) drawEnding();
            else drawMain();

            const bool last = autoFrames != 0 && ++frame >= autoFrames;
            if (last) screenshot();   // 必须在 display() 之前读：交换后缓冲内容就没了
            window.display();
            if (last) { window.close(); break; }
        }
    }

private:
    // ---------- 3. 事件循环（SFML 3：pollEvent 返回 std::optional<Event>） ----------
    void handleEvents() {
        while (const std::optional<sf::Event> event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>()) { window.close(); return; }

            if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
                if (blocked()) continue;
                if (key->code == sf::Keyboard::Key::F5) saveGame();
                if (key->code == sf::Keyboard::Key::F9) loadGame();
            }
            if (const auto* mb = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mb->button != sf::Mouse::Button::Left) continue;
                sf::Vector2f pos(static_cast<float>(mb->position.x),
                                 static_cast<float>(mb->position.y));
                // 复制一份按钮表：回调里可能重建界面
                const auto copy = buttons;
                for (const auto& b : copy)
                    if (b.rect.contains(pos)) { b.onClick(); break; }
            }
        }
    }

    // ---------- 4. 行动 / 周结算 ----------
    void doCommand(std::unique_ptr<ICommand> cmd) {
        ActionOutcome out = Session::runAction(*ctx, *cmd);
        ctx->lastFeedback = out.result.msg;
        if (out.event) modalEvent = out.event;   // 随机事件 → 弹窗让玩家选
        if (out.result.ok && out.result.consumedAp) afterTurn();
    }

    // 一次"消耗行动点"的行动之后：破产检查 → 行动点耗尽则自动周结算
    void afterTurn() {
        if (ctx->flags->has("bankrupt")) { ending = EndingJudge::judge(*ctx); return; }
        if (ctx->time->actionsLeft() == 0 && !ctx->time->isSemesterOver()) endWeek();
    }

    void endWeek() {
        if (ctx->time->isSemesterOver()) { ending = EndingJudge::judge(*ctx); return; }
        WeekSettlement settle(*ctx);
        WeekSettlement::Report rep = settle.run();   // 模板方法：支出→学业→股市→新周
        reportLines = rep.lines;
        reportLines.push_back("现金 " + money(rep.moneyBefore) + " → " + money(rep.moneyAfter));
        auto evs = ctx->events->fixedForWeek(ctx->time->week(), *ctx);
        nextWeekEvent = evs.empty() ? nullptr : evs.front();
        if (ctx->time->isSemesterOver()) {          // 第 18 周结算完 → 判结局
            ending = EndingJudge::judge(*ctx);
            endedThisSession = true;
        }
    }

    void saveGame() {
        Json data = ctx->toJson();
        data["version"] = 1;
        data["rng"] = rng.toJson();
        data["meta"]["week"] = ctx->time->week();
        data["meta"]["money"] = ctx->player->wallet().get();
        std::string err;
        feedback = saves.save(1, data, &err) ? "已存档到槽位 1" : ("存档失败: " + err);
    }

    void loadGame() {
        std::string err;
        Json data = saves.load(1, &err);
        if (data.is_null()) { feedback = "读档失败: " + err; return; }
        ctx->loadFromJson(data);
        if (data.contains("rng")) rng.fromJson(data["rng"]);
        ending = nullptr;
        modalEvent = nullptr;
        reportLines.clear();
        feedback = "已读取槽位 1";
    }

    bool blocked() const { return ending != nullptr || modalEvent != nullptr || !reportLines.empty(); }

    // --auto 模式：自动选第 1 个选项、关掉周报，方便截图/冒烟测试
    void dismissModals() {
        for (int guard = 0; guard < 20; ++guard) {
            if (modalEvent) {
                feedback = Session::applyChoice(*ctx, *modalEvent, 0);
                modalEvent = nullptr;
                afterTurn();
            } else if (!reportLines.empty()) {
                reportLines.clear();
                modalEvent = nextWeekEvent;
                nextWeekEvent = nullptr;
            } else {
                break;
            }
        }
    }

    // ---------- 5. 布局：每帧重建按钮（简单可靠，几十个按钮无性能问题） ----------
    void layoutButtons() {
        buttons.clear();
        // 左栏：6 个地点
        const auto& locs = config.locations();
        for (std::size_t i = 0; i < locs.size(); ++i) {
            const std::string id = locs[i].id;
            const bool here = (ctx->locationId == id);
            buttons.push_back({sf::FloatRect({16.f, 118.f + static_cast<float>(i) * 46.f},
                                             {240.f, 38.f}),
                               (here ? "→ " : "   ") + locs[i].name,
                               [this, id] {
                                   if (blocked()) return;
                                   doCommand(std::make_unique<MoveCommand>(id));
                               }});
        }
        // 中栏：每行商品的买/卖按钮（买卖不耗行动点）
        auto listings = ctx->market->listAt(ctx->locationId);
        for (std::size_t i = 0; i < listings.size(); ++i) {
            const auto& li = listings[i];
            const float y = 145.f + static_cast<float>(i) * 40.f;
            const std::string goodsId = li.goods->id;
            if (li.canBuy)
                buttons.push_back({sf::FloatRect({800.f, y}, {46.f, 32.f}), "买", [this, goodsId] {
                                       if (blocked()) return;
                                       feedback = ctx->trade->buy(*ctx, goodsId, 1).msg;
                                   }});
            if (ctx->player->inventory().find(goodsId))
                buttons.push_back({sf::FloatRect({852.f, y}, {46.f, 32.f}), "卖", [this, goodsId] {
                                       if (blocked()) return;
                                       feedback = ctx->trade->sell(*ctx, goodsId, 1).msg;
                                   }});
        }
        // 右栏：炒股按钮
        buttons.push_back({sf::FloatRect({944.f, 468.f}, {100.f, 36.f}), "买入500", [this] {
                               if (blocked()) return;
                               feedback = ctx->stock->buy(*ctx, 500).msg;
                               afterTurn();     // 可能爆仓
                           }});
        buttons.push_back({sf::FloatRect({1052.f, 468.f}, {100.f, 36.f}), "清仓", [this] {
                               if (blocked()) return;
                               feedback = ctx->stock->sellAll(*ctx).msg;
                               afterTurn();
                           }});
        buttons.push_back({sf::FloatRect({944.f, 512.f}, {100.f, 36.f}), "学股经", [this] {
                               if (blocked()) return;
                               doCommand(std::make_unique<LearnStockCommand>());
                           }});
        buttons.push_back({sf::FloatRect({1052.f, 512.f}, {100.f, 36.f}), "切杠杆", [this] {
                               if (blocked()) return;
                               const auto& opts = ctx->stock->leverageOptions();
                               const int cur = ctx->stock->leverage();
                               std::size_t idx = 0;
                               for (std::size_t k = 0; k < opts.size(); ++k)
                                   if (opts[k] == cur) idx = k;
                               feedback = ctx->stock->setLeverage(opts[(idx + 1) % opts.size()]).msg;
                           }});
        // 底部
        buttons.push_back({sf::FloatRect({930.f, 624.f}, {110.f, 38.f}), "结束本周", [this] {
                               if (blocked()) return;
                               endWeek();
                           }});
        buttons.push_back({sf::FloatRect({1050.f, 624.f}, {110.f, 38.f}), "新游戏", [this] { newGame(); }});
    }

    // ---------- 6. 主界面 ----------
    void drawMain() {
        window.clear(sf::Color(24, 26, 32));
        layoutButtons();
        baseButtons = buttons.size();

        // 顶部状态条：全部来自 GoalTracker::snapshot()（只读快照，别自己算）
        sf::RectangleShape bar({1248.f, 64.f});
        bar.setPosition({16.f, 12.f});
        bar.setFillColor(sf::Color(38, 42, 52));
        window.draw(bar);

        GoalSnapshot s = goals.snapshot(*ctx);
        auto status = makeText(font,
                               "第 " + std::to_string(s.week) + "/" + std::to_string(s.weeks) +
                                   " 周    行动点 " + std::to_string(s.actionsLeft) + "/" +
                                   std::to_string(s.apPerWeek) + "    现金 " + money(s.cash) +
                                   "    总资产 " + money(s.totalAssets) + "    平时分 " +
                                   std::to_string(s.studyScore) + "    体力 " +
                                   std::to_string(s.stamina) + "/" + std::to_string(s.staminaMax) +
                                   "    背包 " + std::to_string(s.slotsUsed) + "/" +
                                   std::to_string(s.slotsMax),
                               19, sf::Color(235, 238, 245));
        status.setPosition({30.f, 32.f});
        window.draw(status);

        // 左栏
        panel(16.f, 90.f, 240.f, 380.f);
        window.draw(place(makeText(font, "地点（点击移动 · 耗 1 行动点）", 15,
                                   sf::Color(150, 200, 255)), 28.f, 94.f));

        // 中栏：市场
        panel(272.f, 90.f, 640.f, 520.f);
        window.draw(place(makeText(font, "市场 · " + locName() + "（买卖不耗行动点）", 17,
                                   sf::Color(255, 220, 150)), 290.f, 96.f));
        drawMarketColumns();

        // 右栏：炒股
        drawStockPanel();

        // 底部反馈（左右两行）
        window.draw(place(makeText(font, "上次行动：" + oneLine(ctx->lastFeedback), 15,
                                   sf::Color(160, 220, 180)), 16.f, 618.f));
        window.draw(place(makeText(font, oneLine(feedback), 15, sf::Color(255, 196, 120)),
                          16.f, 648.f));

        drawButtons(0, baseButtons);   // 先画基础按钮
        if (modalEvent) drawEventDialog();
        else if (!reportLines.empty()) drawReport();
    }

    void drawMarketColumns() {
        window.draw(place(makeText(font, "商品", 14, sf::Color(140, 145, 160)), 290.f, 122.f));
        window.draw(place(makeText(font, "买价", 14, sf::Color(140, 145, 160)), 470.f, 122.f));
        window.draw(place(makeText(font, "卖价", 14, sf::Color(140, 145, 160)), 540.f, 122.f));
        window.draw(place(makeText(font, "持有", 14, sf::Color(140, 145, 160)), 610.f, 122.f));
        window.draw(place(makeText(font, "限购", 14, sf::Color(140, 145, 160)), 670.f, 122.f));
        auto listings = ctx->market->listAt(ctx->locationId);
        for (std::size_t i = 0; i < listings.size(); ++i) {
            const auto& li = listings[i];
            const float y = 146.f + static_cast<float>(i) * 40.f + 4.f;
            const GoodsDef* g = li.goods;
            int owned = 0;
            if (const auto* item = ctx->player->inventory().find(g->id)) owned = item->qty;

            window.draw(place(makeText(font, g->name, 15,
                                       li.canBuy ? sf::Color(225, 230, 240)
                                                 : sf::Color(120, 125, 135)), 290.f, y));
            window.draw(place(makeText(font, li.canBuy ? std::to_string(li.buyPrice) : "—", 15,
                                       sf::Color(255, 170, 150)), 470.f, y));
            window.draw(place(makeText(font, std::to_string(li.sellPrice), 15,
                                       sf::Color(150, 220, 170)), 540.f, y));
            window.draw(place(makeText(font, std::to_string(owned), 15,
                                       sf::Color(200, 205, 215)), 610.f, y));
            window.draw(place(makeText(font, li.canBuy ? std::to_string(li.quotaLeft) : "—", 15,
                                       sf::Color(170, 175, 190)), 670.f, y));
        }
    }

    void drawStockPanel() {
        panel(928.f, 90.f, 336.f, 520.f);
        const StockSystem& st = *ctx->stock;
        window.draw(place(makeText(font, "浦江文旅 SHU   ￥" + fmt2(st.price()), 17,
                                   sf::Color(255, 160, 160)), 944.f, 96.f));

        // K 线图：把 [最低,最高] 线性映射到矩形高度
        const sf::FloatRect chart({944.f, 126.f}, {300.f, 300.f});
        sf::RectangleShape bg({chart.size.x, chart.size.y});
        bg.setPosition(chart.position);
        bg.setFillColor(sf::Color(18, 20, 26));
        window.draw(bg);

        const auto& bars = st.bars();
        if (bars.size() <= 1)
            window.draw(place(makeText(font, "行情还没开始：去行动，K 线才会长出来", 13,
                                       sf::Color(120, 125, 140)), 960.f, 260.f));
        if (!bars.empty()) {
            const std::size_t first = bars.size() > 40 ? bars.size() - 40 : 0;
            double lo = bars[first].l, hi = bars[first].h;
            for (std::size_t i = first; i < bars.size(); ++i) {
                lo = std::min(lo, bars[i].l);
                hi = std::max(hi, bars[i].h);
            }
            if (hi - lo < 1e-6) hi = lo + 1.0;
            const float slotW = chart.size.x / static_cast<float>(bars.size() - first);
            auto yOf = [&](double p) {
                return chart.position.y +
                       chart.size.y * (1.f - static_cast<float>((p - lo) / (hi - lo)));
            };
            for (std::size_t i = first; i < bars.size(); ++i) {
                const StockBar& b = bars[i];
                const float x = chart.position.x + static_cast<float>(i - first) * slotW;
                const bool up = b.c >= b.o;                       // A 股习惯：红涨绿跌
                const sf::Color c = up ? sf::Color(230, 80, 80) : sf::Color(90, 200, 130);
                sf::RectangleShape wick({1.f, std::max(1.f, yOf(b.l) - yOf(b.h))});
                wick.setPosition({x + slotW * 0.5f, yOf(b.h)});
                wick.setFillColor(c);
                window.draw(wick);
                const float top = std::min(yOf(b.o), yOf(b.c));
                sf::RectangleShape body({std::max(2.f, slotW * 0.7f),
                                         std::max(2.f, std::abs(yOf(b.o) - yOf(b.c)))});
                body.setPosition({x + slotW * 0.15f, top});
                body.setFillColor(c);
                window.draw(body);
            }
        }

        window.draw(place(makeText(font, "持仓 " + std::to_string(st.shares()) + " 股   市值 " +
                                             money(static_cast<long long>(st.positionValue())),
                                   14, sf::Color(200, 205, 215)), 944.f, 432.f));
        window.draw(place(makeText(font, "融资负债 " + money(st.loan()) + "   杠杆 x" +
                                             std::to_string(st.leverage()) + "   股力 " +
                                             std::to_string(ctx->player->stockSkill()),
                                   14, sf::Color(200, 205, 215)), 944.f, 556.f));
    }

    void drawEventDialog() {
        const GameEvent& ev = *modalEvent;
        overlay();
        panel(160.f, 130.f, 960.f, 470.f);
        window.draw(place(makeText(font, "【" + ev.name + "】", 24, sf::Color(255, 220, 140)),
                          190.f, 150.f));
        float y = 196.f;
        for (const auto& line : wrap(ev.text, 42)) {
            window.draw(place(makeText(font, line, 17, sf::Color(225, 230, 238)), 190.f, y));
            y += 28.f;
        }
        y += 10.f;
        for (std::size_t i = 0; i < ev.choices.size(); ++i) {
            const sf::FloatRect r({190.f, y + static_cast<float>(i) * 46.f}, {900.f, 38.f});
            // 按钮文案直接交给 drawButtons 画（先画文字再画按钮会被按钮底色盖住）
            buttons.push_back({r, std::to_string(i + 1) + ". " + ev.choices[i].text, [this, i] {
                                   feedback = Session::applyChoice(*ctx, *modalEvent,
                                                                   static_cast<int>(i));
                                   modalEvent = nullptr;
                                   afterTurn();
                               }});
        }
        drawButtons(baseButtons, buttons.size());
    }

    void drawReport() {
        overlay();
        panel(200.f, 120.f, 880.f, 500.f);
        window.draw(place(makeText(font, "周日结算 · 周报", 24, sf::Color(180, 220, 255)),
                          230.f, 140.f));
        float y = 190.f;
        for (const auto& l : reportLines) {
            window.draw(place(makeText(font, "· " + l, 15, sf::Color(220, 226, 235)), 230.f, y));
            y += 28.f;
        }
        const sf::FloatRect r({520.f, 560.f}, {280.f, 40.f});
        buttons.push_back({r, "继续（进入新的一周）", [this] {
                               reportLines.clear();
                               if (nextWeekEvent) {
                                   modalEvent = nextWeekEvent;
                                   nextWeekEvent = nullptr;
                               }
                           }});
        drawButtons(baseButtons, buttons.size());
    }

    void drawEnding() {
        window.clear(sf::Color(12, 14, 20));
        panel(140.f, 120.f, 1000.f, 480.f);
        window.draw(place(makeText(font, "结局 ·《" + ending->title + "》", 30,
                                   sf::Color(255, 210, 130)), 180.f, 150.f));
        float y = 220.f;
        for (const auto& line : wrap(ending->text, 36)) {
            window.draw(place(makeText(font, line, 18, sf::Color(220, 226, 235)), 180.f, y));
            y += 32.f;
        }
        buttons.clear();
        buttons.push_back({sf::FloatRect({520.f, 530.f}, {260.f, 42.f}), "回到标题",
                           [this] { newGame(); }});
        drawButtons(0, buttons.size());
    }

    // ---------- 7. 绘图小工具 ----------
    void drawButtons(std::size_t from, std::size_t to) {
        const sf::Vector2i mp = sf::Mouse::getPosition(window);
        const sf::Vector2f mouse(static_cast<float>(mp.x), static_cast<float>(mp.y));
        for (std::size_t i = from; i < to && i < buttons.size(); ++i) {
            const Button& b = buttons[i];
            const bool hover = b.rect.contains(mouse);
            sf::RectangleShape r({b.rect.size.x, b.rect.size.y});
            r.setPosition(b.rect.position);
            r.setFillColor(hover ? sf::Color(70, 110, 170) : sf::Color(48, 54, 68));
            r.setOutlineThickness(1.f);
            r.setOutlineColor(sf::Color(90, 100, 120));
            window.draw(r);
            if (!b.label.empty()) {
                sf::Text t = makeText(font, b.label, 15, sf::Color(230, 235, 245));
                const sf::FloatRect tb = t.getLocalBounds();
                t.setPosition({b.rect.position.x + (b.rect.size.x - tb.size.x) * 0.5f - tb.position.x,
                               b.rect.position.y + (b.rect.size.y - tb.size.y) * 0.5f - tb.position.y});
                window.draw(t);
            }
        }
    }

    void screenshot() {
        sf::Texture tex;
        if (!tex.resize(sf::Vector2u(1280, 720))) return;   // [[nodiscard]]
        tex.update(window);
        (void)tex.copyToImage().saveToFile("screenshot.png");   // 相对当前工作目录
    }

    void overlay() {
        sf::RectangleShape dim({1280.f, 720.f});
        dim.setFillColor(sf::Color(0, 0, 0, 180));
        window.draw(dim);
    }

    void panel(float x, float y, float w, float h) {
        sf::RectangleShape r({w, h});
        r.setPosition({x, y});
        r.setFillColor(sf::Color(32, 35, 44));
        r.setOutlineThickness(1.f);
        r.setOutlineColor(sf::Color(70, 76, 92));
        window.draw(r);
    }

    static sf::Text place(sf::Text t, float x, float y) {
        t.setPosition({x, y});
        return t;
    }

    std::string locName() const {
        const LocationDef* l = config.location(ctx->locationId);
        return l ? l->name : ctx->locationId;
    }

    // 粗略按"字符数"折行；遇到 UTF-8 续字节就多取几个，避免切碎汉字
    static std::vector<std::string> wrap(const std::string& s, std::size_t perLine) {
        std::vector<std::string> out;
        std::size_t i = 0;
        while (i < s.size()) {
            std::size_t len = perLine;
            while (i + len < s.size() && (static_cast<unsigned char>(s[i + len]) & 0xC0) == 0x80)
                ++len;
            out.push_back(s.substr(i, len));
            i += len;
        }
        return out;
    }

public:
    sf::RenderWindow window{sf::VideoMode({1280u, 720u}), "Huangpu - SFML GUI demo"};
    sf::Font font;
    bool fontLoaded = false;

private:
    ConfigManager config;
    Random rng{20260901};
    EventBus bus;
    SaveManager saves;
    std::unique_ptr<GameContext> ctx;
    GoalTracker goals;

    std::vector<Button> buttons;
    std::size_t baseButtons = 0;
    std::string feedback = "点击左栏地点移动；中栏买卖；右栏炒股。F5 存档 / F9 读档";

    const GameEvent* modalEvent = nullptr;
    const GameEvent* nextWeekEvent = nullptr;
    std::vector<std::string> reportLines;
    const EndingDef* ending = nullptr;
    bool endedThisSession = false;
    bool autoDismiss = false;
};

} // namespace

int main(int argc, char** argv) {
    // 数据目录：默认用 exe 旁边的 data/（双击运行时工作目录就是 exe 所在目录）；
    // 开发时从 build/ 里启动则自动往上找 ../data 或 ../../data。
    std::string dataDir = "data";
    std::string saveDir = "saves";
    unsigned frames = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--data" && i + 1 < argc) dataDir = argv[++i];
        else if (a == "--frames" && i + 1 < argc) frames = static_cast<unsigned>(std::atoi(argv[++i]));
    }
    if (!std::filesystem::exists(dataDir + "/balance.json")) {
        for (const char* candidate : {"../data", "../../data"}) {
            if (std::filesystem::exists(std::string(candidate) + "/balance.json")) {
                dataDir = candidate;
                break;
            }
        }
    }
    try {
        App app(dataDir, saveDir, frames != 0);
        if (!app.fontLoaded) {
            std::printf("[错误] 找不到中文字体（试过 simhei.ttf / msyh.ttc / Deng.ttf）\n");
            return 2;
        }
        app.run(frames);
    } catch (const std::exception& e) {
        std::printf("[启动失败] %s\n", e.what());
        return 1;
    }
    return 0;
}
