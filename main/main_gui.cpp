// ============================================================
// [main] GUI 完整版入口（组长 A · v1.2.0 本地版，不上传）
// Win32 + GDI 窗口界面 + WinMM 程序化音频（BGM 循环 + 音效），
// 复用与控制台完全相同的核心层（GameContext / Session / 命令 /
// 周结算 / 结局判定 / 存档），只替换"屏幕层"。
// 用法：huangpu_gui.exe [--data 目录] [--seed N] [--selftest]
// 成就页展示规则：已解锁 → 名字 + 描述 + 获取条件；
//                未解锁 → 只显示名字。
// ============================================================
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "winmm.lib")

#include "actions/Commands.h"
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
#include "player/Player.h"
#include "player/TradeSystem.h"
#include "save/SaveManager.h"
#include "stock/StockSystem.h"
#include "story/NpcSystem.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"

// ============================================================
// 工具：UTF-8 → UTF-16 / 格式化
// ============================================================
static std::wstring toW(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    return w;
}
static std::string fmtMoney(int v) { return "¥" + std::to_string(v); }
static std::string fmtPrice(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}

// ============================================================
// 音频：程序化生成（零外部资源文件）
// BGM 用 waveOut 循环缓冲；音效用 PlaySound 内存 WAV（异步）。
// ============================================================
namespace audio {

constexpr int kRate = 22050;

struct Pcm {                 // 浮点混音缓冲
    std::vector<float> s;
    void resize(size_t n) { s.assign(n, 0.0f); }
    size_t samples() const { return s.size(); }
};

// 在 pos 样本处叠加一段音：type 0=正弦 1=三角 2=方波 3=噪声；
// freq2>0 时线性滑到 freq2；attackMs/releaseMs 简单包络
void addTone(Pcm& out, size_t pos, double ms, double freq, double freq2,
             int type, double vol, double attackMs, double releaseMs) {
    const size_t n = static_cast<size_t>(ms * kRate / 1000.0);
    const size_t aN = static_cast<size_t>(attackMs * kRate / 1000.0);
    const size_t rN = static_cast<size_t>(releaseMs * kRate / 1000.0);
    double phase = 0.0;
    for (size_t i = 0; i < n; ++i) {
        if (pos + i >= out.samples()) break;
        const double t = static_cast<double>(i) / kRate;
        const double f = (freq2 > 0.0)
                             ? freq + (freq2 - freq) * (static_cast<double>(i) / n)
                             : freq;
        phase += 2.0 * 3.14159265358979 * f / kRate;
        double v;
        switch (type) {
        case 1: { // 三角波
            double ph = phase / (2.0 * 3.14159265358979);
            ph = ph - std::floor(ph);
            v = ph < 0.5 ? (ph * 4.0 - 1.0) : (3.0 - ph * 4.0);
            break;
        }
        case 2:  v = (sin(phase) >= 0.0 ? 1.0 : -1.0) * 0.7; break;   // 方波（限幅）
        case 3:  v = (rand() % 20001 - 10000) / 10000.0 * 0.5; break; // 噪声
        default: v = sin(phase);
        }
        double env = 1.0;
        if (i < aN) env = static_cast<double>(i) / (aN ? aN : 1);
        if (n - i < rN) env = static_cast<double>(n - i) / (rN ? rN : 1);
        out.s[pos + i] += static_cast<float>(v * vol * env);
    }
}

static double midi(double m) { return 440.0 * pow(2.0, (m - 69.0) / 12.0); }

// 以"拍"为单位的音符表合成一段旋律
struct Note { double midi; double beats; int type; double vol; };
void addNotes(Pcm& out, size_t pos, double bpm, const std::vector<Note>& notes) {
    const double spb = 60.0 / bpm; // 每拍秒数
    size_t cur = pos;
    for (const auto& nt : notes) {
        const size_t n = static_cast<size_t>(nt.beats * spb * kRate);
        if (nt.midi > 0)
            addTone(out, cur, nt.beats * spb * 1000.0, midi(nt.midi), 0.0,
                    nt.type, nt.vol, 25.0, 110.0);
        cur += n;
    }
}

static std::vector<BYTE> riff(const std::vector<float>& mix) {
    std::vector<short> pcm(mix.size());
    for (size_t i = 0; i < mix.size(); ++i) {
        float v = mix[i];
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        pcm[i] = static_cast<short>(v * 32000.0f);
    }
    const DWORD dataLen = static_cast<DWORD>(pcm.size() * 2);
    std::vector<BYTE> w(44 + dataLen);
    auto put = [&](size_t at, const char* p, size_t n) {
        for (size_t i = 0; i < n; ++i) w[at + i] = static_cast<BYTE>(p[i]);
    };
    auto put4 = [&](size_t at, DWORD v) {
        w[at] = v & 255; w[at + 1] = (v >> 8) & 255;
        w[at + 2] = (v >> 16) & 255; w[at + 3] = (v >> 24) & 255;
    };
    put(0, "RIFF", 4);  put4(4, 36 + dataLen); put(8, "WAVE", 4);
    put(12, "fmt ", 4); put4(16, 16);
    put4(20, 1); put4(22, 1); put4(24, kRate); put4(28, kRate * 2);
    put4(32, 2); put4(34, 16);
    put(36, "data", 4); put4(40, dataLen);
    memcpy(&w[44], pcm.data(), dataLen);
    return w;
}

// ---- 音效库（名字 → 内存 WAV；程序生命周期内常驻） ----
static std::map<std::string, std::vector<BYTE>> g_sfx;
static bool g_ready = false;
static bool g_muted = false;
static HWAVEOUT g_hWave = nullptr;
static WAVEHDR g_hdr{};
static std::vector<BYTE> g_bgm; // BGM 循环缓冲（waveOut 持有引用，必须常驻）

static void buildSfx() {
    auto mk = [&](const char* name, double ms,
                  const std::vector<std::tuple<size_t, double, double, double, int, double>>& parts) {
        Pcm p;
        p.resize(static_cast<size_t>(ms * kRate / 1000.0));
        for (const auto& [pos, ms2, f, f2, ty, vol] : parts)
            addTone(p, pos, ms2, f, f2, ty, vol, 8.0, 60.0);
        g_sfx[name] = riff(p.s);
    };
    mk("click", 90,  {{0, 45, 1100, 0, 2, 0.16}});
    mk("move", 140,  {{0, 110, 700, 480, 0, 0.18}});
    mk("buy", 220,   {{0, 90, 784, 0, 1, 0.20}, {90, 120, 1175, 0, 1, 0.20}});
    mk("sell", 220,  {{0, 90, 1175, 0, 1, 0.20}, {90, 120, 784, 0, 1, 0.20}});
    mk("coin", 200,  {{0, 60, 1568, 0, 0, 0.18}, {60, 130, 2093, 0, 0, 0.18}});
    mk("error", 220, {{0, 180, 180, 0, 2, 0.20}});
    mk("study", 260, {{0, 100, 523, 0, 1, 0.14}, {110, 150, 659, 0, 1, 0.14}});
    mk("good", 260,  {{0, 110, 659, 0, 1, 0.18}, {110, 140, 880, 0, 1, 0.18}});
    mk("bad", 300,   {{0, 140, 440, 0, 1, 0.16}, {140, 160, 330, 0, 1, 0.16}});
    mk("gift", 300,  {{0, 50, 1046, 0, 0, 0.16}, {50, 50, 1318, 0, 0, 0.16},
                      {100, 50, 1568, 0, 0, 0.16}, {150, 130, 2093, 0, 0, 0.16}});
    mk("sleep", 1000,{{0, 900, 500, 170, 0, 0.11}});
    mk("faint", 650, {{0, 600, 150, 90, 2, 0.22}});
    mk("achieve", 600, {{0, 110, 523, 0, 2, 0.16}, {110, 110, 659, 0, 2, 0.16},
                        {220, 110, 784, 0, 2, 0.16}, {330, 220, 1046, 0, 2, 0.18}});
    mk("settle", 800, {{0, 700, 523, 0, 0, 0.10}, {0, 700, 659, 0, 0, 0.10},
                       {0, 700, 784, 0, 0, 0.10}});
    mk("up", 160,    {{0, 130, 880, 0, 0, 0.18}});
    mk("down", 240,  {{0, 200, 660, 440, 0, 0.18}});
    mk("open", 120,  {{0, 80, 660, 0, 0, 0.13}});
    mk("event", 400, {{0, 110, 622, 0, 1, 0.15}, {110, 110, 466, 0, 1, 0.15},
                      {220, 160, 622, 0, 1, 0.15}});
}

static void buildBgm() {
    // 校园浮生录 · 八小节五声音阶小曲（C-G-Am-F ×2），轻音量循环
    const double bpm = 88.0;
    const double bar = 4.0 * 60.0 / bpm;
    Pcm p;
    p.resize(static_cast<size_t>(8 * bar * kRate));
    std::vector<Note> melody = {
        {76, 2, 0, 0.11}, {79, 1, 0, 0.11}, {81, 1, 0, 0.11},
        {79, 2, 0, 0.11}, {76, 1, 0, 0.11}, {74, 1, 0, 0.11},
        {72, 2, 0, 0.11}, {74, 2, 0, 0.11},
        {76, 3, 0, 0.11}, {0, 1, 0, 0},
        {81, 2, 0, 0.11}, {79, 1, 0, 0.11}, {76, 1, 0, 0.11},
        {79, 2, 0, 0.11}, {81, 1, 0, 0.11}, {84, 1, 0, 0.11},
        {81, 2, 0, 0.11}, {79, 2, 0, 0.11},
        {76, 4, 0, 0.11},
    };
    std::vector<Note> bass; // 每小节根音 2 拍 + 五度 2 拍
    const double roots[] = {48, 43, 45, 41, 48, 43, 45, 41};
    for (double r : roots) {
        bass.push_back({r, 2, 1, 0.09});
        bass.push_back({r + 7, 2, 1, 0.07});
    }
    addNotes(p, 0, bpm, melody);
    addNotes(p, 0, bpm, bass);
    g_bgm = riff(p.s);
}

static void play(const std::string& name) {
    if (!g_ready || g_muted) return;
    auto it = g_sfx.find(name);
    if (it == g_sfx.end()) return;
    PlaySoundW(reinterpret_cast<LPCWSTR>(it->second.data()), nullptr,
               SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

static bool startBgm() {
    if (!g_ready || g_bgm.empty()) return false;
    if (g_hWave) return true;
    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 1;
    wf.nSamplesPerSec = kRate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 2;
    wf.nAvgBytesPerSec = kRate * 2;
    if (waveOutOpen(&g_hWave, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        g_hWave = nullptr;
        return false;
    }
    waveOutSetVolume(g_hWave, 0x33333333); // BGM 音量 ~20%
    ZeroMemory(&g_hdr, sizeof(g_hdr));
    g_hdr.lpData = reinterpret_cast<LPSTR>(g_bgm.data());
    g_hdr.dwBufferLength = static_cast<DWORD>(g_bgm.size());
    g_hdr.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
    g_hdr.dwLoops = 0xFFFFFFFF;
    waveOutPrepareHeader(g_hWave, &g_hdr, sizeof(g_hdr));
    waveOutWrite(g_hWave, &g_hdr, sizeof(g_hdr));
    return true;
}

static void setMuted(bool m) {
    g_muted = m;
    if (!g_hWave) return;
    if (m) waveOutPause(g_hWave);
    else waveOutRestart(g_hWave);
}

static void init() {
    if (g_ready) return;
    buildSfx();
    buildBgm();
    g_ready = true;
    startBgm();
}

static void shutdown() {
    if (g_hWave) {
        waveOutReset(g_hWave);
        waveOutUnprepareHeader(g_hWave, &g_hdr, sizeof(g_hdr));
        waveOutClose(g_hWave);
        g_hWave = nullptr;
    }
}

} // namespace audio

// ============================================================
// 渲染画布 + 按钮
// ============================================================
namespace ui {

constexpr int kW = 1000;
constexpr int kH = 700;

enum Color : int {
    C_BG, C_PANEL, C_BORDER, C_TEXT, C_DIM, C_CYAN, C_GOLD, C_GREEN, C_RED,
    C_MAGENTA, C_YELLOW, C_BTN, C_BTN_HOVER, C_BTN_TEXT, C_UP, C_DOWN,
    C_TITLE, C_WHITE,
};

static const COLORREF kPal[] = {
    RGB(16, 18, 26),   // C_BG
    RGB(26, 30, 42),   // C_PANEL
    RGB(62, 72, 98),   // C_BORDER
    RGB(214, 220, 232),// C_TEXT
    RGB(128, 138, 154),// C_DIM
    RGB(92, 200, 255), // C_CYAN
    RGB(255, 205, 90), // C_GOLD
    RGB(122, 226, 132),// C_GREEN
    RGB(236, 112, 106),// C_RED
    RGB(220, 122, 230),// C_MAGENTA
    RGB(240, 220, 120),// C_YELLOW
    RGB(38, 46, 64),   // C_BTN
    RGB(58, 72, 104),  // C_BTN_HOVER
    RGB(202, 214, 238),// C_BTN_TEXT
    RGB(235, 85, 80),  // C_UP   （A 股习惯：红涨）
    RGB(72, 200, 112), // C_DOWN （绿跌）
    RGB(255, 226, 150),// C_TITLE
    RGB(245, 248, 252),// C_WHITE
};

// 按钮编号（点击分发用）
enum BtnCode {
    B_NONE = 0,
    B_TITLE_NEW, B_TITLE_LOAD, B_TITLE_HELP, B_TITLE_EXIT,
    B_C_MOVE, B_C_MARKET, B_C_WORK, B_C_STUDY, B_C_SOCIAL, B_C_SLEEP,
    B_C_INV, B_C_FINISH, B_C_SAVE, B_C_LOAD, B_C_STOCK, B_C_ACH,
    B_C_HELP, B_C_TITLE, B_C_MUTE,
    B_TRAVEL_LOC, // arg=地点下标
    B_MK_BUY1, B_MK_BUY10, B_MK_MAX, B_MK_SELL, // arg=商品行
    B_BACK,
    B_SO_OPT, B_SO_GIFT, // arg=选项下标
    B_ST_B1, B_ST_B10, B_ST_BALL, B_ST_SELL, B_ST_LEV, B_ST_LEARN, B_ST_CAFF,
    B_SL_SLOT, // arg=槽位
    B_EV_CHOICE, B_EV_OK,
    B_REP_OK,
    B_END_NEXT, B_END_RESTART, B_END_TITLE,
};

struct Btn {
    RECT rc;
    std::wstring label;
    int code = B_NONE;
    int arg = 0;
    bool enabled = true;
    int tone = C_BTN;
};

class Canvas {
public:
    HDC dc = nullptr;
    std::vector<Btn>* btns = nullptr;
    HFONT fS = nullptr, fM = nullptr, fL = nullptr, fXL = nullptr;
    int hoverCode = B_NONE, hoverArg = -1;
    POINT mouse{ -1, -1 };

    void text(int x, int y, const std::wstring& s, COLORREF color, HFONT f) const {
        SelectObject(dc, f);
        SetTextColor(dc, color);
        SetBkMode(dc, TRANSPARENT);
        TextOutW(dc, x, y, s.c_str(), static_cast<int>(s.size()));
    }
    void textN(int x, int y, const std::string& s, int color, HFONT f) const {
        text(x, y, toW(s), color, f);
    }
    int textW(const std::wstring& s, HFONT f) const {
        SelectObject(dc, f);
        SIZE sz{};
        GetTextExtentPoint32W(dc, s.c_str(), static_cast<int>(s.size()), &sz);
        return sz.cx;
    }
    void fill(RECT rc, COLORREF c) const {
        HBRUSH b = CreateSolidBrush(c);
        FillRect(dc, &rc, b);
        DeleteObject(b);
    }
    void panel(RECT rc) const {
        fill(rc, kPal[C_PANEL]);
        HBRUSH b = CreateSolidBrush(kPal[C_BORDER]);
        FrameRect(dc, &rc, b);
        DeleteObject(b);
    }
    void bar(int x, int y, int w, int h, double ratio, COLORREF c) const {
        RECT bg{x, y, x + w, y + h};
        fill(bg, RGB(30, 34, 46));
        if (ratio > 0) {
            RECT fgr{x, y, x + static_cast<int>(w * ratio), y + h};
            if (fgr.right > x) fill(fgr, c);
        }
    }
    // 注册并绘制一个按钮；hover 增亮
    void button(int x, int y, int w, int h, const std::string& label,
                int code, int arg = 0, bool enabled = true, int tone = C_BTN) {
        Btn b;
        b.rc = {x, y, x + w, y + h};
        b.label = toW(label);
        b.code = enabled ? code : B_NONE;
        b.arg = arg;
        b.enabled = enabled;
        b.tone = tone;
        const bool hov = b.code != B_NONE && b.code == hoverCode && b.arg == hoverArg;
        fill(b.rc, enabled ? (hov ? kPal[C_BTN_HOVER] : kPal[tone]) : RGB(28, 32, 44));
        HBRUSH br = CreateSolidBrush(enabled ? kPal[C_BORDER] : RGB(40, 46, 60));
        FrameRect(dc, &b.rc, br);
        DeleteObject(br);
        SelectObject(dc, fM);
        SetTextColor(dc, enabled ? kPal[C_BTN_TEXT] : kPal[C_DIM]);
        SetBkMode(dc, TRANSPARENT);
        SIZE sz{};
        GetTextExtentPoint32W(dc, b.label.c_str(), static_cast<int>(b.label.size()), &sz);
        TextOutW(dc, x + (w - sz.cx) / 2, y + (h - sz.cy) / 2, b.label.c_str(),
                 static_cast<int>(b.label.size()));
        if (btns) btns->push_back(b);
    }
    // 中文按显示宽度折行
    std::vector<std::wstring> wrap(const std::wstring& s, int maxW, HFONT f) const {
        std::vector<std::wstring> out;
        size_t start = 0;
        while (start < s.size()) {
            size_t end = s.find(L'\n', start);
            std::wstring line = s.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
            start = (end == std::wstring::npos) ? s.size() : end + 1;
            std::wstring cur;
            for (wchar_t ch : line) {
                std::wstring probe = cur + ch;
                if (textW(probe, f) > maxW && !cur.empty()) {
                    out.push_back(cur);
                    cur.assign(1, ch);
                } else {
                    cur.push_back(ch);
                }
            }
            out.push_back(cur);
        }
        return out;
    }
};

} // namespace ui

// GUI 代码全程使用 ui:: 下的常量/工具（单翻译单元，直接引入）
using namespace ui;

// ============================================================
// GUI 应用（镜像 Game 的流程编排，屏幕层换成窗口 UI）
// ============================================================
using ui::Canvas;
using ui::kPal;
using ui::BtnCode;

enum Screen { SC_TITLE, SC_CAMPUS, SC_TRAVEL, SC_MARKET, SC_INV, SC_SOCIAL, SC_STOCK, SC_SAVELOAD, SC_ACH, SC_HELP };

class GuiApp {
public:
    ConfigManager cfg;
    Random rng;
    EventBus bus;
    SaveManager saves;
    std::unique_ptr<GameContext> ctx;

    Screen sc = SC_TITLE;
    bool saveMode_ = false;
    std::string mkFeedback_ = "买低卖高，限购每日刷新。";
    std::string slFeedback_;
    std::string soFeedback_;
    std::string stFeedback_ = "股价随你的每次行动与周日结算走一根 K 线。";
    // 社交
    struct SocialOpt { std::string text; int delta; };
    std::vector<SocialOpt> soOpts_;
    std::string soNpc_, soNpcName_;
    bool soHasGift_ = false;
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
        : cfg(dataDir), rng(seed), saves(saveDir) {}

    // ---- 模态优先级：结局 > 周报 > 事件 > 普通屏 ----
    bool endingActive() const { return ending_ != nullptr; }
    bool modalActive() const { return endingActive() || repActive_ || evCur_; }

    // ---- 流程（与 Game.cpp 同一套编排） ----
    void newGame() {
        ctx = std::make_unique<GameContext>(cfg, rng, bus);
        ctx->initNewGame();
        evQueue_.clear();
        evCur_ = nullptr;
        evResolved_ = false;
        repActive_ = false;
        endAfterRep_ = false;
        ending_ = nullptr;
        endingPage_ = 0;
        sc = SC_CAMPUS;
        mkFeedback_ = "买低卖高，限购每日刷新。";
        stFeedback_ = "股价随你的每次行动与周日结算走一根 K 线。";
        ctx->lastFeedback = "开学了。启动资金 ¥" + std::to_string(cfg.balance().startMoney) +
                            "，这学期不再向家里要钱。";
        for (const GameEvent* ev : ctx->events->fixedForWeek(1, *ctx)) evQueue_.push_back(ev);
        audio::play("settle");
        popNextEvent();
    }

    bool loadGame(int slot, std::string& err) {
        Json data = saves.load(slot, &err);
        if (data.is_null()) return false;
        try {
            if (!ctx) ctx = std::make_unique<GameContext>(cfg, rng, bus);
            ctx->loadFromJson(data);
            if (data.contains("rng")) rng.fromJson(data["rng"]);
            evQueue_.clear();
            evCur_ = nullptr;
            repActive_ = false;
            ending_ = nullptr;
            endingPage_ = 0;
            endAfterRep_ = false;
            sc = SC_CAMPUS;
            popNextEvent();
            return true;
        } catch (const std::exception& e) {
            err = std::string("读档失败: ") + e.what();
            return false;
        }
    }

    bool saveGame(int slot, std::string& err) {
        if (!ctx) {
            err = "当前没有进行中的游戏";
            return false;
        }
        Json data = ctx->toJson();
        data["version"] = 1;
        data["rng"] = rng.toJson();
        data["meta"]["week"] = ctx->time->week();
        data["meta"]["money"] = ctx->player->wallet().get();
        return saves.save(slot, data, &err);
    }

    void performAction(std::unique_ptr<ICommand> cmd) {
        GameContext* c = ctx.get();
        if (!c || !cmd || modalActive()) return;
        ActionOutcome out = Session::runAction(*c, *cmd);
        c->lastFeedback = out.result.msg;
        audio::play(out.result.ok ? "click" : "error");
        if (out.event) evQueue_.push_back(out.event);
        checkBankruptcy();
        for (const auto& name : c->checkAchievements()) {
            c->lastFeedback += "\n🏆 成就解锁：" + name;
            audio::play("achieve");
        }
        if (out.weekAdvanced && !c->time->isSemesterOver()) requestEndWeek();
        popNextEvent();
    }

    void checkBankruptcy() {
        GameContext* c = ctx.get();
        if (!c || endingActive()) return;
        if (c->flags->has("bankrupt") && !c->time->isSemesterOver()) {
            decideEnding();
            repActive_ = false;
            evQueue_.clear();
            evCur_ = nullptr;
        }
    }

    void decideEnding() {
        GameContext* c = ctx.get();
        if (!c || endingActive()) return;
        ending_ = EndingJudge::judge(*c);
        endingPage_ = 0;
        audio::play("faint");
    }

    // [8] 快进到周日结算：剩余天数逐日睡过，然后周结算
    void finishWeekNow() {
        GameContext* c = ctx.get();
        if (!c || modalActive() || c->time->isSemesterOver()) return;
        audio::play("sleep");
        while (true) {
            const bool weekRolled = c->time->advanceDay();
            c->player->energy().restoreFull();
            c->handleNewDay();
            c->stock->onTick(*c);
            if (weekRolled || c->time->isSemesterOver()) break;
        }
        checkBankruptcy();
        if (!endingActive()) requestEndWeek();
    }

    void requestEndWeek() {
        GameContext* c = ctx.get();
        if (!c || endingActive()) return;
        WeekSettlement settle(*c);
        rep_ = settle.run();
        repActive_ = true;
        audio::play("settle");
        std::string err;
        saveGame(SaveManager::kAutoSlot, err); // 每周日自动存档
        if (c->flags->has("bankrupt") || c->time->isSemesterOver()) {
            endAfterRep_ = true; // 周报关闭后进入结局
        } else {
            for (const GameEvent* ev : c->events->fixedForWeek(c->time->week(), *c))
                evQueue_.push_back(ev);
        }
    }

    void popNextEvent() {
        if (evCur_ || !ctx) return;
        if (!evQueue_.empty()) {
            evCur_ = evQueue_.front();
            evQueue_.pop_front();
            evResolved_ = false;
            evResult_.clear();
            audio::play("event");
        }
    }

    void closeEvent() {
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
        audio::play("open");
    }

    // ---- 社交屏进入：抽取三选一（与 SocialScreen::onEnter 同逻辑） ----
    void enterSocial() {
        GameContext* c = ctx.get();
        if (!c) return;
        soFeedback_.clear();
        const LocationDef* loc = c->config.location(c->locationId);
        if (!loc || loc->npcId.empty() || !c->config.npc(loc->npcId)) {
            soOpts_.clear();
            soNpcName_ = "";
            soFeedback_ = "这里没有能社交的人。";
            return;
        }
        soNpc_ = loc->npcId;
        soNpcName_ = c->config.npc(soNpc_)->name;
        const SocialPoolDef* pool = c->config.socialPool(soNpc_);
        if (!pool || pool->positive.empty() || pool->neutral.empty() || pool->negative.empty()) {
            soOpts_.clear();
            soFeedback_ = "（" + soNpcName_ + " 还没有可聊的话题池）";
            return;
        }
        soOpts_ = {
            {pool->positive[c->rng.next() % pool->positive.size()], +5},
            {pool->neutral[c->rng.next() % pool->neutral.size()], 0},
            {pool->negative[c->rng.next() % pool->negative.size()], -5},
        };
        for (int i = static_cast<int>(soOpts_.size()) - 1; i > 0; --i) {
            int j = static_cast<int>(c->rng.next() % static_cast<std::uint64_t>(i + 1));
            std::swap(soOpts_[static_cast<std::size_t>(i)], soOpts_[static_cast<std::size_t>(j)]);
        }
        soHasGift_ = !pool->giftGoods.empty() &&
                     c->player->inventory().find(pool->giftGoods) != nullptr;
    }

    // ---- 炒股按钮（镜像 StockScreen） ----
    void stockBuy(int yuan) {
        GameContext* c = ctx.get();
        if (!c) return;
        TradeResult r = c->stock->buy(*c, yuan);
        stFeedback_ = r.msg;
        audio::play(r.ok ? (r.amount >= 0 ? "buy" : "down") : "error");
        checkBankruptcy();
    }
    void stockSell() {
        GameContext* c = ctx.get();
        if (!c) return;
        TradeResult r = c->stock->sellAll(*c);
        stFeedback_ = r.msg;
        audio::play(r.ok ? (r.amount > 0 ? "coin" : "sell") : "error");
        checkBankruptcy();
    }
    void stockCycleLev() {
        GameContext* c = ctx.get();
        if (!c) return;
        const auto& opts = c->stock->leverageOptions();
        int cur = c->stock->leverage();
        int idx = 0;
        for (int i = 0; i < static_cast<int>(opts.size()); ++i)
            if (opts[i] == cur) idx = i;
        TradeResult r = c->stock->setLeverage(opts[(idx + 1) % opts.size()]);
        stFeedback_ = r.msg;
        audio::play("click");
    }
    void stockLearn() {
        GameContext* c = ctx.get();
        if (!c) return;
        ActionOutcome out = Session::runAction(*c, LearnStockCommand());
        c->lastFeedback = out.result.msg;
        audio::play(out.result.ok ? "study" : "error");
        if (out.event) evQueue_.push_back(out.event);
        checkBankruptcy();
        for (const auto& name : c->checkAchievements()) {
            c->lastFeedback += "\n🏆 成就解锁：" + name;
            audio::play("achieve");
        }
        stFeedback_ = out.result.msg;
        if (out.weekAdvanced && !c->time->isSemesterOver()) requestEndWeek();
        popNextEvent();
    }
    void stockCaffeine() {
        GameContext* c = ctx.get();
        if (!c) return;
        ActionOutcome out = Session::runAction(*c, CaffeineCommand());
        stFeedback_ = out.result.msg;
        audio::play(out.result.ok ? "up" : "error");
        for (const auto& name : c->checkAchievements()) {
            stFeedback_ += "\n🏆 成就解锁：" + name;
            audio::play("achieve");
        }
    }

    // ---- 市场交易（镜像 MarketScreen，直接走 TradeSystem） ----
    void marketTrade(int row, bool isBuy, int mode) {
        GameContext* c = ctx.get();
        if (!c) return;
        auto listings = c->market->listAt(c->locationId);
        if (row < 0 || row >= static_cast<int>(listings.size())) return;
        const Market::Listing& li = listings[static_cast<std::size_t>(row)];
        const std::string& goodsId = li.goods->id;
        int qty = 1;
        if (mode == 2) { // 10
            qty = 10;
        } else if (mode == 3) { // max
            if (isBuy) {
                int affordable = li.buyPrice > 0 ? c->player->wallet().get() / li.buyPrice : 0;
                int fit = c->player->inventory().freeSlots() / li.goods->slots;
                qty = std::min({li.quotaLeft, affordable, fit});
            } else {
                const Inventory::Item* item = c->player->inventory().find(goodsId);
                qty = item ? item->qty : 0;
            }
        }
        TradeResult r = isBuy ? c->trade->buy(*c, goodsId, qty)
                              : c->trade->sell(*c, goodsId, qty);
        mkFeedback_ = r.msg;
        audio::play(r.ok ? (isBuy ? "buy" : "coin") : "error");
        std::string faintMsg;
        if (c->handleFaintAndAdvance(faintMsg)) requestEndWeek(); // 交易跨过周日凌晨
        if (!faintMsg.empty()) mkFeedback_ = faintMsg;
        if (repActive_ || endingActive()) return;
        for (const auto& name : c->checkAchievements()) {
            mkFeedback_ += "\n🏆 成就解锁：" + name;
            audio::play("achieve");
        }
    }
};

// ============================================================
// 绘制
// ============================================================
static GuiApp* g_app = nullptr;
static std::vector<ui::Btn> g_btns;
static HWND g_hwnd = nullptr;
static HDC g_memDC = nullptr;
static HBITMAP g_memBmp = nullptr;
static HFONT g_fS, g_fM, g_fL, g_fXL;

static void invalidate() {
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

// 屏幕通用页眉/提示
static void drawTopBar(Canvas& cv) {
    GuiApp& app = *g_app;
    RECT hud{0, 0, ui::kW, 64};
    cv.fill(hud, kPal[ui::C_PANEL]);
    RECT line{0, 64, ui::kW, 66};
    cv.fill(line, kPal[ui::C_BORDER]);
    GameContext* c = app.ctx.get();
    int x = 24;
    cv.textN(x, 12, fmtMoney(c->player->wallet().get()), kPal[ui::C_GREEN], cv.fL);
    x += cv.textW(toW(fmtMoney(c->player->wallet().get())), cv.fL) + 24;
    std::string clock = "第" + std::to_string(c->time->week()) + "周 " +
                        c->time->dayName() + " " + c->time->clockText();
    cv.textN(x, 14, clock, kPal[ui::C_TEXT], cv.fM);
    x += cv.textW(toW(clock), cv.fM) + 20;
    bool rain = c->time->weather() == 1;
    cv.textN(x, 14, rain ? "雨" : "晴", rain ? kPal[ui::C_CYAN] : kPal[ui::C_YELLOW], cv.fM);
    x += 40;
    // 体力条
    double ratio = c->player->energy().max() > 0
                       ? static_cast<double>(c->player->energy().get()) / c->player->energy().max()
                       : 0.0;
    cv.bar(x, 18, 120, 16, ratio,
           ratio > 0.30 ? kPal[ui::C_GREEN] : kPal[ui::C_RED]);
    std::string stam = "体力 " + std::to_string(c->player->energy().get()) + "/" +
                       std::to_string(c->player->energy().max());
    cv.textN(x, 38, stam, kPal[ui::C_DIM], cv.fS);
    x += 140;
    std::string right = "平时分 " + std::to_string(c->player->studyScore()) +
                        " · 股力 " + std::to_string(c->player->stockSkill()) +
                        " · 背包 " + std::to_string(c->player->inventory().usedSlots()) + "/" +
                        std::to_string(c->player->inventory().capacity());
    cv.textN(x, 14, right, kPal[ui::C_TEXT], cv.fM);
    // 静音按钮（右上角）
    cv.button(ui::kW - 120, 14, 96, 30, g_app && audio::g_muted ? "♪ 已静音" : "♪ 音乐开",
              B_C_MUTE, 0, true, ui::C_BTN);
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
    RECT full{0, 0, ui::kW, ui::kH};
    cv.fill(full, kPal[ui::C_BG]);
    cv.text((ui::kW - cv.textW(L"《黄埔江上又一人》", cv.fXL)) / 2, 120,
            L"《黄埔江上又一人》", kPal[ui::C_TITLE], cv.fXL);
    cv.text((ui::kW - cv.textW(L"· 校 园 浮 生 录 ·", cv.fL)) / 2, 185,
            L"· 校 园 浮 生 录 ·", kPal[ui::C_CYAN], cv.fL);
    cv.text((ui::kW - cv.textW(L"别人向东追日出，你向西赶日落。", cv.fM)) / 2, 240,
            L"别人向东追日出，你向西赶日落。", kPal[ui::C_TEXT], cv.fM);
    cv.text((ui::kW - cv.textW(L"—— 一个上海书大学生的十八周。", cv.fM)) / 2, 268,
            L"—— 一个上海书大学生的十八周。", kPal[ui::C_DIM], cv.fM);
    int bx = (ui::kW - 280) / 2;
    cv.button(bx, 340, 280, 52, "新学期开始", B_TITLE_NEW, 0, true, ui::C_BTN);
    cv.button(bx, 404, 280, 52, "读取存档", B_TITLE_LOAD);
    cv.button(bx, 468, 280, 52, "玩法说明", B_TITLE_HELP);
    cv.button(bx, 532, 280, 52, "退出", B_TITLE_EXIT);
    cv.text((ui::kW - cv.textW(L"v1.2.0 · GUI 完整版（窗口界面 + 音频）· 面向对象程序设计课程项目", cv.fS)) / 2,
            640, L"v1.2.0 · GUI 完整版（窗口界面 + 音频）· 面向对象程序设计课程项目",
            kPal[ui::C_DIM], cv.fS);
}

static void drawCampus(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    const LocationDef* loc = c->config.location(c->locationId);
    int y = 84;
    std::string head = "当前地点：" + (loc ? loc->name : c->locationId) +
                       "（目标：期末总资产 ≥ " + fmtMoney(c->config.balance().targetMoney) + "，不挂科）";
    cv.textN(28, y, head, kPal[ui::C_TITLE], cv.fL);
    y += 34;
    cv.textN(28, y, loc ? loc->desc : "", kPal[ui::C_DIM], cv.fM);
    y += 26;
    int n = 0;
    for (const auto& r : c->rumors) {
        if (n >= 2) break;
        cv.textN(28, y + n * 20, "情报：" + r, kPal[ui::C_MAGENTA], cv.fS);
        ++n;
    }
    y += 46;
    RECT fbArea{28, y, ui::kW - 28, y + 110};
    cv.fill(fbArea, RGB(22, 26, 36));
    drawFeedback(cv, 40, y + 8, ui::kW - 80, c->lastFeedback, 4);
    y += 122;
    // 按钮网格（2 行 × 6 + 1 行）
    const int bw = 148, bh = 46, gap = 12;
    int gx = 28, gy = y;
    std::string socialLabel = "社交";
    if (loc && !loc->npcId.empty() && c->config.npc(loc->npcId))
        socialLabel = "社交(" + c->config.npc(loc->npcId)->name + ")";
    cv.button(gx, gy, bw, bh, "移动", B_C_MOVE);
    cv.button(gx + (bw + gap), gy, bw, bh, "市场", B_C_MARKET);
    cv.button(gx + 2 * (bw + gap), gy, bw, bh, "打工", B_C_WORK);
    cv.button(gx + 3 * (bw + gap), gy, bw, bh, "学习", B_C_STUDY);
    cv.button(gx + 4 * (bw + gap), gy, bw, bh, socialLabel, B_C_SOCIAL);
    cv.button(gx + 5 * (bw + gap), gy, bw, bh, "睡觉", B_C_SLEEP);
    gy += bh + gap;
    cv.button(gx, gy, bw, bh, "背包", B_C_INV);
    cv.button(gx + (bw + gap), gy, bw, bh, "快进到周日", B_C_FINISH);
    cv.button(gx + 2 * (bw + gap), gy, bw, bh, "存档", B_C_SAVE);
    cv.button(gx + 3 * (bw + gap), gy, bw, bh, "读档", B_C_LOAD);
    cv.button(gx + 4 * (bw + gap), gy, bw, bh, "炒股", B_C_STOCK);
    cv.button(gx + 5 * (bw + gap), gy, bw, bh, "成就", B_C_ACH);
    gy += bh + gap;
    cv.button(gx, gy, bw, bh, "玩法说明", B_C_HELP);
    cv.button(gx + (bw + gap), gy, bw, bh, "回到标题", B_C_TITLE);
    RECT hint{0, ui::kH - 30, ui::kW, ui::kH};
    cv.fill(hint, kPal[ui::C_PANEL]);
    cv.text(24, ui::kH - 26, L"鼠标点击按钮 · M 静音 · 24:00 后记得回宿舍睡觉，熬过凌晨 2 点会昏迷",
            kPal[ui::C_DIM], cv.fS);
}

static void drawTravel(Canvas& cv) {
    GameContext* c = g_app->ctx.get();
    drawTopBar(cv);
    cv.textN(28, 84, "去哪儿？（移动耗 " + std::to_string(c->config.balance().moveStamina) +
             " 点体力 · " + std::to_string(c->config.balance().moveHours) + " 小时；雨天额外耗体力）",
             kPal[ui::C_TITLE], cv.fL);
    int y = 136;
    int i = 0;
    for (const auto& l : c->config.locations()) {
        bool here = l.id == c->locationId;
        std::string label = (here ? "→ " : "  ") + l.name + "  " + l.desc;
        cv.button(28, y, 944, 46, label, here ? B_NONE : B_TRAVEL_LOC, i, !here,
                  ui::C_BTN);
        y += 54;
        ++i;
    }
    cv.button(28, y + 6, 160, 40, "返回 (ESC)", B_BACK);
}

static void drawMarket(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    const LocationDef* loc = c->config.location(c->locationId);
    std::string head = "市场 · " + (loc ? loc->name : c->locationId);
    cv.textN(28, 84, head, kPal[ui::C_TITLE], cv.fL);
    // 每日特惠提示
    if (c->market->hasSpecial()) {
        const GoodsDef* g = c->config.goods(c->market->specialGoods());
        const LocationDef* sl = c->config.location(c->market->specialLoc());
        if (g && sl) {
            std::string sp = "今日特惠：" + sl->name + " × " + g->name + " 75 折！";
            cv.textN(ui::kW - 360, 92, sp, kPal[ui::C_GOLD], cv.fM);
        }
    }
    // 表头
    int y = 126;
    int x = 40;
    cv.text(x, y, L"商品", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 130, y, L"买价", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 220, y, L"卖价", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 310, y, L"持有", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 380, y, L"限购余", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 460, y, L"趋势", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 510, y, L"备注", kPal[ui::C_DIM], cv.fS);
    y += 24;
    auto listings = c->market->listAt(c->locationId);
    int row = 0;
    for (const auto& li : listings) {
        RECT rowBg{32, y, ui::kW - 32, y + 34};
        cv.fill(rowBg, row % 2 ? RGB(24, 28, 38) : RGB(28, 32, 44));
        bool special = c->market->isSpecial(c->locationId, li.goods->id);
        if (special) cv.fill(rowBg, RGB(60, 50, 26));
        cv.textN(x + 4, y + 8, li.goods->name, kPal[ui::C_TEXT], cv.fM);
        if (li.canBuy)
            cv.textN(x + 130, y + 8, std::to_string(li.buyPrice), kPal[ui::C_GREEN], cv.fM);
        else
            cv.text(x + 130, y + 8, L"—", kPal[ui::C_DIM], cv.fM);
        cv.textN(x + 220, y + 8, std::to_string(li.sellPrice), kPal[ui::C_YELLOW], cv.fM);
        const Inventory::Item* item = c->player->inventory().find(li.goods->id);
        cv.textN(x + 310, y + 8, std::to_string(item ? item->qty : 0), kPal[ui::C_TEXT], cv.fM);
        if (li.canBuy)
            cv.textN(x + 380, y + 8, std::to_string(li.quotaLeft), kPal[ui::C_TEXT], cv.fM);
        else
            cv.text(x + 380, y + 8, L"—", kPal[ui::C_DIM], cv.fM);
        std::string arrow = c->market->trendArrow(c->locationId, li.goods->id);
        bool up = arrow.size() >= 3 && static_cast<unsigned char>(arrow[2]) == 0xB2;
        cv.textN(x + 460, y + 8, arrow.empty() ? "─" : arrow,
                 up ? kPal[ui::C_UP] : (arrow.empty() ? kPal[ui::C_DIM] : kPal[ui::C_DOWN]), cv.fM);
        std::string note;
        if (special) note = "★特惠";
        else if (!li.canBuy) note = "只卖不买";
        else if (li.quotaLeft <= 0) note = "今日限购完";
        cv.textN(x + 510, y + 8, note, special ? kPal[ui::C_GOLD] : kPal[ui::C_DIM], cv.fS);
        // 操作按钮
        bool canBuy = li.canBuy && li.quotaLeft > 0;
        cv.button(x + 600, y + 4, 60, 26, "买1", B_MK_BUY1, row, canBuy);
        cv.button(x + 666, y + 4, 60, 26, "买10", B_MK_BUY10, row, canBuy);
        cv.button(x + 732, y + 4, 66, 26, "买max", B_MK_MAX, row, canBuy);
        cv.button(x + 804, y + 4, 66, 26, "卖max", B_MK_SELL, row, true);
        y += 34;
        ++row;
    }
    y += 12;
    drawFeedback(cv, 32, y, ui::kW - 80, app.mkFeedback_, 3);
    cv.button(28, ui::kH - 52, 160, 40, "返回 (ESC)", B_BACK);
}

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
        y += 26;
        int row = 0;
        for (const auto& item : c->player->inventory().items()) {
            const GoodsDef* g = c->config.goods(item.goodsId);
            if (!g) continue;
            RECT rowBg{32, y, ui::kW - 32, y + 32};
            cv.fill(rowBg, row % 2 ? RGB(24, 28, 38) : RGB(28, 32, 44));
            cv.textN(40, y + 6, g->name, kPal[ui::C_TEXT], cv.fM);
            cv.textN(180, y + 6, "x" + std::to_string(item.qty), kPal[ui::C_TEXT], cv.fM);
            cv.textN(280, y + 6, std::to_string(static_cast<int>(item.avgCost)),
                     kPal[ui::C_TEXT], cv.fM);
            int sellHere = c->market->sellPrice(c->locationId, item.goodsId);
            cv.textN(380, y + 6, std::to_string(sellHere), kPal[ui::C_YELLOW], cv.fM);
            long long diff = static_cast<long long>(sellHere) * item.qty -
                             static_cast<long long>(item.avgCost) * item.qty;
            cv.textN(500, y + 6, (diff >= 0 ? "+" : "") + std::to_string(diff),
                     diff >= 0 ? kPal[ui::C_GREEN] : kPal[ui::C_RED], cv.fM);
            y += 32;
            ++row;
        }
    }
    cv.button(28, ui::kH - 52, 160, 40, "返回 (ESC)", B_BACK);
}

static void drawSocial(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    if (app.soNpcName_.empty()) {
        cv.textN(28, 84, "社交", kPal[ui::C_TITLE], cv.fL);
        drawFeedback(cv, 32, 130, ui::kW - 80, app.soFeedback_, 2);
        cv.button(28, ui::kH - 52, 160, 40, "返回 (ESC)", B_BACK);
        return;
    }
    cv.textN(28, 84, "社交 · " + app.soNpcName_ + "（2 小时 · 体力 -" +
             std::to_string(c->config.balance().socialStamina) + "）",
             kPal[ui::C_TITLE], cv.fL);
    int aff = c->npcs->affinity(app.soNpc_);
    cv.textN(28, 120, "当前好感：" + std::to_string(aff) + "（每周没聊天会自然衰减）",
             kPal[ui::C_MAGENTA], cv.fM);
    cv.textN(28, 150, "和" + app.soNpcName_ + "待在一起，你想做点什么？（不显示分值，凭情商选）",
             kPal[ui::C_TEXT], cv.fM);
    int y = 186;
    int i = 0;
    for (const auto& opt : app.soOpts_) {
        cv.button(28, y, 944, 52, opt.text, B_SO_OPT, i);
        y += 62;
        ++i;
    }
    if (app.soHasGift_) {
        const SocialPoolDef* pool = c->config.socialPool(app.soNpc_);
        const GoodsDef* g = c->config.goods(pool->giftGoods);
        if (g) cv.button(28, y, 944, 46, "送「" + g->name + "」（好感 +" +
                         std::to_string(pool->giftAffinity) + " · 1 小时 · 3 体力）",
                         B_SO_GIFT, 0, true, ui::C_BTN);
    }
    if (!app.soFeedback_.empty()) drawFeedback(cv, 32, ui::kH - 100, ui::kW - 80, app.soFeedback_, 2);
    cv.button(28, ui::kH - 52, 160, 40, "返回 (ESC)", B_BACK);
}

static void drawStockChart(Canvas& cv, RECT area) {
    GameContext* c = g_app->ctx.get();
    const auto& bars = c->stock->bars();
    cv.panel(area);
    if (bars.size() < 2) {
        cv.text(area.left + 12, area.top + 12, L"（暂无行情）", kPal[ui::C_DIM], cv.fM);
        return;
    }
    constexpr int kShow = 32;
    std::size_t start = bars.size() > kShow ? bars.size() - kShow : 0;
    double lo = bars[start].l, hi = bars[start].h;
    for (std::size_t i = start; i < bars.size(); ++i) {
        lo = std::min(lo, bars[i].l);
        hi = std::max(hi, bars[i].h);
    }
    const double avg = c->stock->shares() > 0 ? c->stock->avgCost() : 0.0;
    if (avg > 0) { lo = std::min(lo, avg); hi = std::max(hi, avg); }
    if (hi - lo < 1e-9) hi = lo + 1.0;
    const double pad = (hi - lo) * 0.06;
    lo -= pad;
    hi += pad;
    const int chartH = area.bottom - area.top - 36;
    auto yOf = [&](double p) {
        return area.top + 6 + static_cast<int>((hi - p) / (hi - lo) * chartH);
    };
    // 横向网格 + 价格标签
    for (int g = 0; g <= 4; ++g) {
        double p = hi - (hi - lo) * g / 4.0;
        int y = yOf(p);
        HPEN pen = CreatePen(PS_DOT, 1, RGB(48, 56, 74));
        SelectObject(cv.dc, pen);
        MoveToEx(cv.dc, area.left + 8, y, nullptr);
        LineTo(cv.dc, area.right - 58, y);
        DeleteObject(pen);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%.1f", p);
        cv.textN(area.right - 54, y - 8, buf, kPal[ui::C_DIM], cv.fS);
    }
    // 蜡烛
    const int bw = (area.right - area.left - 70) / kShow;
    HGDIOBJ oldPen = nullptr;
    HGDIOBJ oldBr = nullptr;
    std::size_t idx = 0;
    for (std::size_t i = start; i < bars.size(); ++i, ++idx) {
        const StockBar& b = bars[i];
        const bool up = b.c >= b.o;
        const COLORREF col = kPal[up ? ui::C_UP : ui::C_DOWN];
        const int x = area.left + 12 + static_cast<int>(idx) * bw + bw / 2;
        HPEN pen = CreatePen(PS_SOLID, 1, col);
        HBRUSH br = CreateSolidBrush(col);
        oldPen = SelectObject(cv.dc, pen);
        oldBr = SelectObject(cv.dc, br);
        MoveToEx(cv.dc, x, yOf(b.h), nullptr);
        LineTo(cv.dc, x, yOf(b.l));
        int yTop = yOf(std::max(b.o, b.c));
        int yBot = yOf(std::min(b.o, b.c));
        if (yBot - yTop < 1) yBot = yTop + 1;
        RECT body{x - bw / 2 + 1, yTop, x + bw / 2 - 1, yBot};
        FillRect(cv.dc, &body, br);
        DeleteObject(pen);
        DeleteObject(br);
    }
    if (oldPen) SelectObject(cv.dc, oldPen);
    if (oldBr) SelectObject(cv.dc, oldBr);
    // 均价线（持仓时）
    if (avg > 0) {
        HPEN pen = CreatePen(PS_DASH, 1, kPal[ui::C_GOLD]);
        SelectObject(cv.dc, pen);
        int y = yOf(avg);
        MoveToEx(cv.dc, area.left + 8, y, nullptr);
        LineTo(cv.dc, area.right - 58, y);
        DeleteObject(pen);
        cv.textN(area.left + 8, y - 16, "均价 " + fmtPrice(avg), kPal[ui::C_GOLD], cv.fS);
    }
    cv.textN(area.left + 10, area.top + 8,
             "浦江文旅（SHU） 现价 " + fmtPrice(c->stock->price()),
             kPal[ui::C_WHITE], cv.fM);
}

static void drawStock(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    RECT chart{28, 80, 700, 470};
    drawStockChart(cv, chart);
    // 右侧信息栏
    RECT info{712, 80, ui::kW - 28, 470};
    cv.panel(info);
    int x = 726, y = 94;
    auto line = [&](const std::string& k, const std::string& v, int col) {
        cv.textN(x, y, k, kPal[ui::C_DIM], cv.fM);
        cv.textN(x + 90, y, v, kPal[col], cv.fM);
        y += 26;
    };
    line("持仓", std::to_string(c->stock->shares()) + " 股",
         c->stock->shares() > 0 ? ui::C_TEXT : ui::C_DIM);
    line("市值", fmtPrice(c->stock->positionValue()), ui::C_TEXT);
    if (c->stock->shares() > 0)
        line("浮动盈亏", (c->stock->unrealizedPnl() >= 0 ? "+" : "") +
             fmtPrice(c->stock->unrealizedPnl()),
             c->stock->unrealizedPnl() >= 0 ? ui::C_UP : ui::C_DOWN);
    line("净值", fmtPrice(c->stock->equity()),
         c->stock->equity() >= 0 ? ui::C_TEXT : ui::C_RED);
    line("融资欠款", fmtMoney(static_cast<int>(c->stock->loan())),
         c->stock->loan() > 0 ? ui::C_RED : ui::C_DIM);
    line("杠杆", "x" + std::to_string(c->stock->leverage()), ui::C_YELLOW);
    line("股力", std::to_string(c->player->stockSkill()) + "/" +
         std::to_string(c->config.balance().stockSkillMax), ui::C_CYAN);
    if (c->player->stockSkill() >= c->config.balance().stockIndicatorSkill2)
        cv.textN(x, y, "指标：短期趋势 ✓ 庄家动向 ✓", kPal[ui::C_GOLD], cv.fS);
    else if (c->player->stockSkill() >= c->config.balance().stockIndicatorSkill1)
        cv.textN(x, y, "指标：短期趋势 ✓（庄家动向需股力 60）", kPal[ui::C_GOLD], cv.fS);
    else
        cv.textN(x, y, "指标：股力 30 解锁趋势、60 解锁庄家动向", kPal[ui::C_DIM], cv.fS);
    if (!c->stock->notice().empty()) {
        RECT nr{x - 6, y + 12, ui::kW - 40, y + 12 + 60};
        cv.fill(nr, RGB(70, 34, 34));
        int n = 0;
        for (const auto& w : cv.wrap(toW(c->stock->notice()), ui::kW - 60, cv.fS)) {
            if (n >= 2) break;
            cv.text(x, y + 20 + n * 18, w, kPal[ui::C_RED], cv.fS);
            ++n;
        }
    }
    // 操作按钮
    const int bw = 148, bh = 46, gap = 12;
    int bx = 28, by = 490;
    cv.button(bx, by, bw, bh, "买入 100", B_ST_B1);
    cv.button(bx + (bw + gap), by, bw, bh, "买入 1000", B_ST_B10);
    cv.button(bx + 2 * (bw + gap), by, bw, bh, "买入 全部现金", B_ST_BALL);
    cv.button(bx + 3 * (bw + gap), by, bw, bh, "清仓", B_ST_SELL);
    by += bh + gap;
    std::string lev = "杠杆 x" + std::to_string(c->stock->leverage()) + " → 切换";
    cv.button(bx, by, bw, bh, lev, B_ST_LEV);
    cv.button(bx + (bw + gap), by, bw, bh,
              "学股市知识 (-" + std::to_string(c->config.balance().learnStockStaminaCost) + "体力)",
              B_ST_LEARN);
    cv.button(bx + 2 * (bw + gap), by, bw, bh,
              "咖啡提神 (+" + std::to_string(c->config.balance().caffeineStamina) + "体力)",
              B_ST_CAFF);
    cv.button(bx + 3 * (bw + gap), by, bw, bh, "返回 (ESC)", B_BACK);
    drawFeedback(cv, 32, ui::kH - 96, ui::kW - 80, app.stFeedback_, 3);
}

static void drawSaveload(Canvas& cv) {
    GuiApp& app = *g_app;
    if (app.ctx) drawTopBar(cv); // 标题页读档时没有对局，跳过 HUD
    cv.textN(28, 84, app.saveMode_ ? "保存进度" : "读取进度", kPal[ui::C_TITLE], cv.fL);
    int y = 130;
    for (const auto& s : app.saves.listSlots()) {
        std::string label = (s.slot == SaveManager::kAutoSlot ? "[自动档] " : "[槽位 " +
                             std::to_string(s.slot) + "] ") +
                            (s.exists ? s.summary : "（空）");
        cv.button(28, y, 944, 44, label, B_SL_SLOT, s.slot, true,
                  s.exists ? ui::C_BTN_HOVER : ui::C_BTN);
        y += 52;
    }
    drawFeedback(cv, 32, y + 8, ui::kW - 80, app.slFeedback_, 2);
    cv.button(28, ui::kH - 52, 160, 40, "返回 (ESC)", B_BACK);
}

static void drawAchievements(Canvas& cv) {
    // 展示规则：已解锁 → 名字 + 描述 + 获取条件；未解锁 → 只显示名字
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    int got = 0;
    for (const auto& a : c->config.achievements())
        if (c->flags->has("ach_" + a.id)) ++got;
    cv.textN(28, 84, "成就 · 已解锁 " + std::to_string(got) + "/" +
             std::to_string(c->config.achievements().size()),
             kPal[ui::C_TITLE], cv.fL);
    cv.textN(28, 120, "已解锁的成就展示描述与获取条件；未解锁的成就只能看到名字 —— 自己去探索吧。",
             kPal[ui::C_DIM], cv.fS);
    int y = 152;
    for (const auto& a : c->config.achievements()) {
        const bool unlocked = c->flags->has("ach_" + a.id);
        RECT rowBg{28, y, ui::kW - 28, y + (unlocked ? 88 : 52)};
        cv.panel(rowBg);
        if (unlocked) {
            cv.textN(44, y + 12, "✔ " + a.name, kPal[ui::C_GOLD], cv.fL);
            cv.textN(60, y + 46, a.desc, kPal[ui::C_TEXT], cv.fM);
            cv.textN(60, y + 68, "获取条件：" + a.hint, kPal[ui::C_DIM], cv.fS);
        } else {
            cv.textN(44, y + 14, "？ " + a.name + "（？？？？？）", kPal[ui::C_DIM], cv.fM);
        }
        y += unlocked ? 98 : 62;
    }
    cv.button(28, ui::kH - 52, 160, 40, "返回 (ESC)", B_BACK);
}

static void drawHelp(Canvas& cv) {
    if (g_app->ctx) drawTopBar(cv); // 标题页玩法说明时没有对局，跳过 HUD
    cv.textN(28, 84, "玩法说明", kPal[ui::C_TITLE], cv.fL);
    const char* lines[] = {
        "· 一学期 16 个教学周 + 第 17、18 周考试周（共 18 周）；每天 8:00 起床，24 小时制。",
        "· 行动按 小时+体力 计费：移动 1h、学习/社交/学股市 2h、打工 8h；买卖 1h 一趟市场。",
        "· 24:00 后仍不睡，熬过凌晨 2 点会昏迷 —— 送校医院扣钱并降低体力上限！",
        "· 回宿舍睡觉推进到次日 8 点：睡得越久回得越多，睡满 8 小时回满；10% 概率失眠。",
        "· 学习一次 +3 平时分（考试周冲刺加成）；社交三选一（+5/0/-5 不显示分值）+ 专属送礼。",
        "· 每周结算：没聊过天的 NPC 好感 -2；天气每天随机，雨天雨伞涨价、移动更累。",
        "· 市场每天随机一个「地点 × 商品」75 折特惠 —— 赶集前先看一眼。",
        "· 炒股：K 线 + 鼠标交易，耗体力不耗时；杠杆爆仓欠债 ≥ ¥3000 → 《破产清算》。",
        "· 咖啡提神：炒股屏消耗 1 张咖啡券 +15 体力，不耗时间。",
        "· 成就：达标自动弹提示，成就页可查看已解锁成就的条件；未解锁只见名字。",
        "· 情报来自室友，每周一条，80% 准确 —— 剩下的 20% 就是人生。",
    };
    int y = 130;
    for (const char* l : lines) {
        cv.textN(40, y, l, kPal[ui::C_TEXT], cv.fM);
        y += 30;
    }
    cv.button(28, ui::kH - 52, 160, 40, "返回 (ESC)", B_BACK);
}

static void drawEvent(Canvas& cv) {
    GuiApp& app = *g_app;
    const GameEvent* ev = app.evCur_;
    if (!ev) return;
    RECT dlg{120, 100, ui::kW - 120, ui::kH - 100};
    cv.fill(RECT{0, 0, ui::kW, ui::kH}, RGB(8, 9, 14));
    g_btns.clear(); // 模态层：下层按钮不再响应点击
    cv.panel(dlg);
    cv.textN(dlg.left + 24, dlg.top + 18, "【" + ev->name + "】", kPal[ui::C_GOLD], cv.fL);
    int y = dlg.top + 62;
    for (const auto& w : cv.wrap(toW(ev->text), dlg.right - dlg.left - 48, cv.fM)) {
        cv.text(dlg.left + 24, y, w, kPal[ui::C_TEXT], cv.fM);
        y += 24;
    }
    y += 14;
    if (!app.evResolved_) {
        int i = 0;
        for (const auto& choice : ev->choices) {
            cv.button(dlg.left + 24, y, dlg.right - dlg.left - 48, 44,
                      std::to_string(i + 1) + ". " + choice.text, B_EV_CHOICE, i);
            y += 54;
            ++i;
        }
    } else {
        for (const auto& w : cv.wrap(toW(app.evResult_), dlg.right - dlg.left - 48, cv.fM)) {
            cv.text(dlg.left + 24, y, w, kPal[ui::C_YELLOW], cv.fM);
            y += 24;
        }
        cv.button(dlg.left + 24, y + 12, 200, 44, "继续", B_EV_OK);
    }
}

static void drawReport(Canvas& cv) {
    GuiApp& app = *g_app;
    RECT dlg{150, 90, ui::kW - 150, ui::kH - 90};
    cv.fill(RECT{0, 0, ui::kW, ui::kH}, RGB(8, 9, 14));
    g_btns.clear(); // 模态层：下层按钮不再响应点击
    cv.panel(dlg);
    cv.textN(dlg.left + 24, dlg.top + 16, "周日结算 · 第 " + std::to_string(app.rep_.week) + " 周结束",
             kPal[ui::C_TITLE], cv.fL);
    int y = dlg.top + 58;
    for (const auto& l : app.rep_.lines) {
        for (const auto& w : cv.wrap(toW("· " + l), dlg.right - dlg.left - 48, cv.fM)) {
            cv.text(dlg.left + 24, y, w, kPal[ui::C_TEXT], cv.fM);
            y += 22;
        }
    }
    y += 8;
    std::string delta = "现金：" + fmtMoney(app.rep_.moneyBefore) + " → " +
                        fmtMoney(app.rep_.moneyAfter);
    cv.textN(dlg.left + 24, y, delta,
             app.rep_.moneyAfter >= app.rep_.moneyBefore ? kPal[ui::C_GREEN] : kPal[ui::C_RED],
             cv.fL);
    cv.button(dlg.left + 24, y + 40, 240, 46, "进入新的一周", B_REP_OK);
}

static void drawEnding(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    const EndingDef* e = app.ending_;
    RECT dlg{110, 70, ui::kW - 110, ui::kH - 70};
    cv.fill(RECT{0, 0, ui::kW, ui::kH}, RGB(8, 9, 14));
    g_btns.clear(); // 模态层：下层按钮不再响应点击
    cv.panel(dlg);
    if (app.endingPage_ == 1) {
        cv.textN(dlg.left + 24, dlg.top + 30, "重新开局？", kPal[ui::C_TITLE], cv.fXL);
        cv.text(dlg.left + 24, dlg.top + 90, L"十八周，一本账，一段赶路的日子。", kPal[ui::C_TEXT], cv.fL);
        cv.text(dlg.left + 24, dlg.top + 126, L"江水向东，你向西——要不要再赶一程？", kPal[ui::C_CYAN], cv.fL);
        cv.button(dlg.left + 24, dlg.top + 190, 320, 52,
                  "重新开局（启动资金 ¥" + std::to_string(c->config.balance().startMoney) + "）",
                  B_END_RESTART);
        cv.button(dlg.left + 24, dlg.top + 256, 320, 52, "回到标题", B_END_TITLE);
        return;
    }
    cv.textN(dlg.left + 24, dlg.top + 18, "结局 · 《" + e->title + "》", kPal[ui::C_GOLD], cv.fXL);
    int y = dlg.top + 70;
    for (const auto& w : cv.wrap(toW(e->text), dlg.right - dlg.left - 48, cv.fM)) {
        if (y > dlg.bottom - 190) break;
        cv.text(dlg.left + 24, y, w, kPal[ui::C_TEXT], cv.fM);
        y += 22;
    }
    y += 10;
    int portfolio = c->trade->estimatePortfolioValue(*c);
    std::string stat1 = "期末总资产：" + fmtMoney(c->player->wallet().get() + portfolio) +
                        "（目标 " + fmtMoney(c->config.balance().targetMoney) + "）";
    std::string stat2 = "平时分 " + std::to_string(c->player->studyScore()) +
                        (c->flags->has("failed") ? "（挂科）" : "（未挂科）") +
                        " · 交易笔数 " + std::to_string(c->player->ledger().size());
    std::string stat3 = "好感：室友 " + std::to_string(c->npcs->affinity("roommate")) +
                        " · 学长 " + std::to_string(c->npcs->affinity("senior")) +
                        " · 学姐 " + std::to_string(c->npcs->affinity("xuejie"));
    cv.textN(dlg.left + 24, y, stat1, kPal[ui::C_CYAN], cv.fM);
    cv.textN(dlg.left + 24, y + 24, stat2, kPal[ui::C_TEXT], cv.fM);
    cv.textN(dlg.left + 24, y + 48, stat3, kPal[ui::C_TEXT], cv.fM);
    if (c->flags->has("bankrupt"))
        cv.textN(dlg.left + 24, y + 72,
                 "债务状况：欠债 ¥" + std::to_string(-c->player->wallet().get()) + " —— 征信已破产",
                 kPal[ui::C_RED], cv.fM);
    cv.button(dlg.left + 24, dlg.bottom - 64, 240, 46, "继续", B_END_NEXT);
}

static void drawApp(Canvas& cv) {
    GuiApp& app = *g_app;
    g_btns.clear();
    RECT full{0, 0, ui::kW, ui::kH};
    cv.fill(full, kPal[ui::C_BG]);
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
    case SC_ACH:      drawAchievements(cv); break;
    case SC_HELP:     drawHelp(cv); break;
    default:          drawCampus(cv); break;
    }
    // 模态覆盖层（结局 > 周报 > 事件）
    if (app.endingActive()) drawEnding(cv);
    else if (app.repActive_) drawReport(cv);
    else if (app.evCur_) drawEvent(cv);
}

// ============================================================
// 点击分发
// ============================================================
static void doBack() {
    GuiApp& app = *g_app;
    audio::play("open");
    if (!app.ctx) { // 无对局（标题延伸屏）→ 回标题
        app.sc = SC_TITLE;
        return;
    }
    if (app.sc == SC_CAMPUS) return; // 主界面不退
    app.sc = SC_CAMPUS;
}

static void onButton(int code, int arg) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    switch (code) {
    case B_NONE:
        return;
    // ---- 标题 ----
    case B_TITLE_NEW:   app.newGame(); break;
    case B_TITLE_LOAD:  app.saveMode_ = false; app.slFeedback_.clear(); app.sc = SC_SAVELOAD; break;
    case B_TITLE_HELP:  app.sc = SC_HELP; break;
    case B_TITLE_EXIT:  app.quit_ = true; PostQuitMessage(0); break;
    // ---- 校园 ----
    case B_C_MOVE:    app.sc = SC_TRAVEL; audio::play("open"); break;
    case B_C_MARKET:  app.sc = SC_MARKET; app.mkFeedback_ = "买低卖高，限购每日刷新。"; audio::play("open"); break;
    case B_C_WORK:    app.performAction(std::make_unique<WorkCommand>()); break;
    case B_C_STUDY:   app.performAction(std::make_unique<StudyCommand>()); break;
    case B_C_SOCIAL:  app.enterSocial(); app.sc = SC_SOCIAL; audio::play("open"); break;
    case B_C_SLEEP:   app.performAction(std::make_unique<SleepCommand>()); break;
    case B_C_INV:     app.sc = SC_INV; audio::play("open"); break;
    case B_C_FINISH:  app.finishWeekNow(); break;
    case B_C_SAVE:    app.saveMode_ = true; app.slFeedback_.clear(); app.sc = SC_SAVELOAD; audio::play("open"); break;
    case B_C_LOAD:    app.saveMode_ = false; app.slFeedback_.clear(); app.sc = SC_SAVELOAD; audio::play("open"); break;
    case B_C_STOCK:   app.sc = SC_STOCK; audio::play("open"); break;
    case B_C_ACH:     app.sc = SC_ACH; audio::play("open"); break;
    case B_C_HELP:    app.sc = SC_HELP; audio::play("open"); break;
    case B_C_TITLE:   app.backToTitle(); break;
    case B_C_MUTE:    audio::setMuted(!audio::g_muted); break;
    // ---- 移动 ----
    case B_TRAVEL_LOC: {
        const auto& locs = c->config.locations();
        if (arg >= 0 && arg < static_cast<int>(locs.size())) {
            app.performAction(std::make_unique<MoveCommand>(locs[static_cast<std::size_t>(arg)].id));
            app.sc = SC_CAMPUS;
        }
        break;
    }
    // ---- 市场 ----
    case B_MK_BUY1:  app.marketTrade(arg, true, 1); break;
    case B_MK_BUY10: app.marketTrade(arg, true, 2); break;
    case B_MK_MAX:   app.marketTrade(arg, true, 3); break;
    case B_MK_SELL:  app.marketTrade(arg, false, 3); break;
    case B_BACK:     doBack(); break;
    // ---- 社交 ----
    case B_SO_OPT:
        if (arg >= 0 && arg < static_cast<int>(app.soOpts_.size())) {
            const auto& opt = app.soOpts_[static_cast<std::size_t>(arg)];
            app.performAction(std::make_unique<SocialPickCommand>(app.soNpc_, opt.text, opt.delta));
            app.soFeedback_ = c->lastFeedback;
            app.sc = SC_CAMPUS;
        }
        break;
    case B_SO_GIFT:
        app.performAction(std::make_unique<GiftCommand>(app.soNpc_));
        app.soFeedback_ = c->lastFeedback;
        app.sc = SC_CAMPUS;
        break;
    // ---- 炒股 ----
    case B_ST_B1:    app.stockBuy(100); break;
    case B_ST_B10:   app.stockBuy(1000); break;
    case B_ST_BALL:  app.stockBuy(c->player->wallet().get()); break;
    case B_ST_SELL:  app.stockSell(); break;
    case B_ST_LEV:   app.stockCycleLev(); break;
    case B_ST_LEARN: app.stockLearn(); break;
    case B_ST_CAFF:  app.stockCaffeine(); break;
    // ---- 存读档 ----
    case B_SL_SLOT: {
        std::string err;
        if (app.saveMode_) {
            app.slFeedback_ = app.saveGame(arg, err)
                                  ? "已保存到槽位 " + std::to_string(arg)
                                  : "保存失败: " + err;
            audio::play("coin");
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
            app.evResult_ = Session::applyChoice(*app.ctx, *app.evCur_, arg);
            app.evResolved_ = true;
            audio::play("click");
        }
        break;
    case B_EV_OK:
        app.closeEvent();
        break;
    // ---- 周报 ----
    case B_REP_OK:
        app.repActive_ = false;
        if (app.endAfterRep_) {
            app.endAfterRep_ = false;
            app.decideEnding();
        }
        break;
    // ---- 结局 ----
    case B_END_NEXT:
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
    invalidate();
}

// hover 状态存全局（Canvas 每帧重建）
static int g_hoverCode = B_NONE;
static int g_hoverArg = -1;

static void onClick(int px, int py) {
    POINT pt{px, py};
    for (const auto& b : g_btns) {
        if (b.code != B_NONE && PtInRect(&b.rc, pt)) {
            audio::play("click");
            onButton(b.code, b.arg);
            return;
        }
    }
}

static void updateHover(int px, int py) {
    POINT pt{px, py};
    int code = B_NONE, arg = -1;
    for (const auto& b : g_btns) {
        if (b.code != B_NONE && PtInRect(&b.rc, pt)) {
            code = b.code;
            arg = b.arg;
            break;
        }
    }
    if (code != g_hoverCode || arg != g_hoverArg) {
        g_hoverCode = code;
        g_hoverArg = arg;
        invalidate();
    }
}

// ============================================================
// 键盘
// ============================================================
static void onKey(WPARAM vk) {
    GuiApp& app = *g_app;
    if (vk == 'M') {
        audio::setMuted(!audio::g_muted);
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
    if (app.sc == SC_TITLE) return;
    if (vk == VK_ESCAPE) {
        doBack();
        invalidate();
        return;
    }
    if (app.sc == SC_STOCK) { // 快捷键 1-7 与按钮一致
        int idx = -1;
        if (vk >= '1' && vk <= '7') idx = static_cast<int>(vk - '1');
        const int codes[] = {B_ST_B1, B_ST_B10, B_ST_BALL, B_ST_SELL, B_ST_LEV, B_ST_LEARN, B_ST_CAFF};
        if (idx >= 0) onButton(codes[idx], 0);
    }
}

// ============================================================
// 窗口过程
// ============================================================
static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        Canvas cv;
        cv.dc = g_memDC;
        cv.btns = &g_btns;
        cv.fS = g_fS;
        cv.fM = g_fM;
        cv.fL = g_fL;
        cv.fXL = g_fXL;
        cv.hoverCode = g_hoverCode;
        cv.hoverArg = g_hoverArg;
        drawApp(cv);
        BitBlt(hdc, 0, 0, ui::kW, ui::kH, g_memDC, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        onClick(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
        return 0;
    case WM_MOUSEMOVE:
        updateHover(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
        return 0;
    case WM_KEYDOWN:
        onKey(wp);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ============================================================
// --selftest：不开窗口/不发声，把 GUI 层的流程编排完整跑一遍
// ============================================================
namespace {
int g_sfFailed = 0;
int g_sfTotal = 0;
void sfCheck(bool cond, const std::string& what) {
    ++g_sfTotal;
    std::cout << (cond ? "  [PASS] " : "  [FAIL] ") << what << "\n";
    if (!cond) ++g_sfFailed;
}
} // namespace

static int runSelfTest() {
    std::cout << "GUI 自测（逻辑层，无窗口无音频）\n";
    GuiApp& app = *g_app;
    try {
        // 1. 新游戏
        app.newGame();
        sfCheck(app.ctx != nullptr, "新游戏创建 GameContext");
        sfCheck(app.sc == SC_CAMPUS, "新游戏进入校园屏");
        sfCheck(app.ctx->time->week() == 1, "第 1 周开始");
        GameContext& ctx = *app.ctx;

        // 2. 固定事件（开学）弹窗 → 选择第一项
        if (app.evCur_) {
            sfCheck(app.evCur_->choices.size() >= 1, "开学事件带选项");
            int n = static_cast<int>(app.evCur_->choices.size());
            app.evResult_ = Session::applyChoice(ctx, *app.evCur_, 0);
            app.evResolved_ = true;
            sfCheck(ctx.flags->has("evt_done_" + app.evCur_->id), "事件选择写入 flag");
            app.closeEvent();
            (void)n;
        } else {
            sfCheck(false, "开学事件弹窗");
        }

        // 3. 移动 → 学习
        ActionResult mv = MoveCommand("library").execute(ctx);
        sfCheck(mv.ok && ctx.locationId == "library", "移动到图书馆");
        int scoreBefore = ctx.player->studyScore();
        ActionResult st = StudyCommand().execute(ctx);
        sfCheck(st.ok && ctx.player->studyScore() == scoreBefore + ctx.config.balance().studyGain,
                "学习 +平时分");

        // 4. 社交（在图书馆对学长）+ 送礼前置
        app.soNpc_ = "senior";
        ActionResult sp = SocialPickCommand("senior", "请教考研经验", 5).execute(ctx);
        sfCheck(sp.ok, "社交执行成功");
        ctx.player->inventory().add("milk_tea", 1, 0.0, 1);
        ctx.player->inventory().add("coffee_ticket", 2, 0.0, 1);

        // 5. 市场交易（教育超市买卖咖啡券）
        ActionResult mv2 = MoveCommand("store").execute(ctx);
        sfCheck(mv2.ok, "移动到教育超市");
        TradeResult tb = ctx.trade->buy(ctx, "coffee_ticket", 2);
        sfCheck(tb.ok, "买入咖啡券 x2");
        TradeResult ts = ctx.trade->sell(ctx, "coffee_ticket", 1);
        sfCheck(ts.ok, "卖出咖啡券 x1");

        // 6. 炒股：买入 → 清仓
        TradeResult sb = ctx.stock->buy(ctx, 100);
        sfCheck(sb.ok && ctx.stock->shares() > 0, "炒股买入建仓");
        TradeResult ss = ctx.stock->sellAll(ctx);
        sfCheck(ss.ok && ctx.stock->shares() == 0, "清仓平掉");

        // 7. 咖啡提神
        int energyBefore = ctx.player->energy().get();
        ActionResult cf = CaffeineCommand().execute(ctx);
        sfCheck(cf.ok && ctx.player->energy().get() >= energyBefore, "咖啡提神回体力");

        // 8. 回宿舍睡觉 → 次日 8:00
        ActionResult mv3 = MoveCommand("dorm").execute(ctx);
        sfCheck(mv3.ok, "回宿舍");
        ActionResult sl = SleepCommand().execute(ctx);
        sfCheck(sl.ok && ctx.time->hour() == 8, "睡觉推进到次日 8:00");

        // 9. 快进到周日结算
        app.finishWeekNow();
        sfCheck(app.repActive_, "周结算弹出周报");
        sfCheck(!app.rep_.lines.empty(), "周报非空");
        sfCheck(ctx.time->week() >= 2, "进入第 2 周");
        onButton(B_REP_OK, 0); // 关闭周报（若有固定事件则入队）
        while (app.evCur_) {
            app.evResult_ = Session::applyChoice(ctx, *app.evCur_, 0);
            app.evResolved_ = true;
            app.closeEvent();
        }

        // 10. 存档/读档往返
        int moneyBefore = ctx.player->wallet().get();
        std::string err;
        sfCheck(app.saveGame(3, err), "保存到槽位 3");
        int weekBefore = ctx.time->week();
        ctx.player->wallet().add(777);
        sfCheck(app.loadGame(3, err), "读档槽位 3");
        sfCheck(app.ctx->player->wallet().get() == moneyBefore && app.ctx->time->week() == weekBefore,
                "读档后钱/周数一致");

        // 11. 成就：达标解锁，flag 防重复
        auto newly = app.ctx->checkAchievements();
        app.ctx->player->wallet().add(20000); // 总资产超 8000
        newly = app.ctx->checkAchievements();
        sfCheck(!newly.empty(), "现金达标解锁成就");
        sfCheck(app.ctx->flags->has("ach_first_gold"), "成就 flag 写入");
        sfCheck(app.ctx->checkAchievements().empty(), "不重复解锁");
        app.saveGame(3, err); // 重存槽 3：带已解锁成就，供 GUI 成就页视觉验证

        // 12. 成就数据带 hint（GUI 展示获取条件用）
        bool hasHint = true;
        for (const auto& a : app.cfg.achievements())
            if (a.hint.empty()) hasHint = false;
        sfCheck(hasHint, "全部成就带 hint 获取条件文本");

        // 13. 结局判定 + 重新开局
        app.ctx->flags->set("bankrupt");
        app.checkBankruptcy();
        sfCheck(app.endingActive(), "破产 flag → 结局激活");
        sfCheck(app.ending_ != nullptr && app.endingPage_ == 0, "结局页 0（结局文本）");
        onButton(B_END_NEXT, 0);
        sfCheck(app.endingPage_ == 1, "结局页 1（重新开局）");
        onButton(B_END_RESTART, 0);
        sfCheck(!app.endingActive() && app.ctx && app.ctx->time->week() == 1, "重新开局回到第 1 周");
        onButton(B_END_TITLE, 0);
        app.backToTitle();
        sfCheck(app.sc == SC_TITLE && !app.ctx, "回标题清空对局");
    } catch (const std::exception& e) {
        sfCheck(false, std::string("自测异常: ") + e.what());
    }
    std::cout << "==== GUI 自测结果: " << (g_sfTotal - g_sfFailed) << "/" << g_sfTotal << " 通过 ====\n";
    return g_sfFailed == 0 ? 0 : 1;
}

// ============================================================
// WinMain
// ============================================================
static void createFonts() {
    g_fS = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    g_fM = CreateFontW(-17, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    g_fL = CreateFontW(-22, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    g_fXL = CreateFontW(-34, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nShow) {
    std::string dataDir = "data";
    std::uint64_t seed = 20260901;
    bool selftest = false;
    for (int i = 1; i < __argc; ++i) {
        std::string a = __argv[i];
        if (a == "--data" && i + 1 < __argc) dataDir = __argv[++i];
        else if (a == "--seed" && i + 1 < __argc) seed = std::strtoull(__argv[++i], nullptr, 10);
        else if (a == "--selftest") selftest = true;
    }
    // 兼容从 build/ 或 build-gui/ 目录启动：向上找 data/
    namespace fs = std::filesystem;
    std::string saveDir = "saves";
    if (!fs::exists(dataDir + "/balance.json") && fs::exists("../data/balance.json")) {
        dataDir = "../data";
        saveDir = "../saves";
    }

    try {
        static GuiApp app(dataDir, saveDir, seed); // 大对象：静态存储期
        g_app = &app;

        if (selftest) return runSelfTest();

        SetProcessDPIAware();
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = wndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
        wc.hbrBackground = CreateSolidBrush(kPal[ui::C_BG]);
        wc.lpszClassName = L"HuangpuSimGui";
        wc.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));      // IDI_APPLICATION
        RegisterClassExW(&wc);

        RECT wr{0, 0, ui::kW, ui::kH};
        AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX), FALSE);
        g_hwnd = CreateWindowW(wc.lpszClassName,
                               L"《黄埔江上又一人》· 校园浮生录 — GUI 完整版 v1.2.0",
                               WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX),
                               CW_USEDEFAULT, CW_USEDEFAULT,
                               wr.right - wr.left, wr.bottom - wr.top,
                               nullptr, nullptr, hInst, nullptr);
        if (!g_hwnd) return 2;

        HDC winDc = GetDC(g_hwnd);
        g_memDC = CreateCompatibleDC(winDc);
        g_memBmp = CreateCompatibleBitmap(winDc, ui::kW, ui::kH);
        SelectObject(g_memDC, g_memBmp);
        ReleaseDC(g_hwnd, winDc);
        createFonts();

        audio::init(); // 程序化生成 + BGM 循环启动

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
        DeleteObject(g_memBmp);
        DeleteDC(g_memDC);
        DeleteObject(g_fS);
        DeleteObject(g_fM);
        DeleteObject(g_fL);
        DeleteObject(g_fXL);
        return 0;
    } catch (const std::exception& e) {
        MessageBoxW(nullptr, toW(std::string("[启动失败] ") + e.what()).c_str(),
                    L"校园浮生录", MB_ICONERROR);
        return 1;
    }
}