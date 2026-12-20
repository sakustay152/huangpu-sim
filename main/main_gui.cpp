// ============================================================
// [main] GUI 完整版入口（v1.3.0 校园经营版）
// Win32 + GDI 窗口界面、地点贴图与 WinMM 循环配乐。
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
#include "util/JsonUtil.h"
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
static std::string fmtMoney(long long v) {
    auto amount = std::to_string(v);
    return v < 0 ? "-¥" + amount.substr(1) : "¥" + amount;
}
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
static std::vector<BYTE> g_bgm;         // 宿舍/校园默认主题 BGM 循环缓冲（常驻）
static std::vector<BYTE> g_bgmStock;    // 炒股主题 BGM 缓冲
static std::vector<BYTE> g_bgmCanteen;  // 地点主题：第一食堂
static std::vector<BYTE> g_bgmStore;    // 地点主题：教育超市
static std::vector<BYTE> g_bgmLibrary;  // 地点主题：图书馆
static std::vector<BYTE> g_bgmWestgate; // 地点主题：西门夜市
static std::vector<BYTE> g_bgmClub;     // 地点主题：大学生活动中心
static std::string g_currentTrack = "campus"; // 当前音轨名（campus=宿舍/校园默认）
static int g_volume = 2;                // 音量档位 0..4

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
    // R19：股市专属音效
    mk("bigbuy", 320,   {{0, 100, 523, 0, 2, 0.22}, {100, 100, 659, 0, 2, 0.22},
                         {200, 140, 784, 0, 2, 0.24}});
    mk("liquidate", 900,{{0, 500, 200, 60, 2, 0.26}, {450, 400, 90, 45, 3, 0.30}});
    mk("news", 220,     {{0, 70, 1568, 0, 0, 0.16}, {80, 130, 2093, 0, 0, 0.16}});
    mk("margin", 700,   {{0, 140, 880, 0, 2, 0.18}, {160, 140, 660, 0, 2, 0.18},
                         {320, 140, 880, 0, 2, 0.18}, {480, 180, 660, 0, 2, 0.18}});
    mk("breaker", 800,  {{0, 700, 1200, 300, 0, 0.16}});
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

// R5：炒股主题 —— A 小调紧张风（方波主旋律 + 三角贝斯，更快）
static void buildStockBgm() {
    const double bpm = 116.0;
    const double bar = 4.0 * 60.0 / bpm;
    Pcm p;
    p.resize(static_cast<size_t>(8 * bar * kRate));
    std::vector<Note> melody = { // A 小调五声（A C D E G）
        {69, 1, 2, 0.08}, {72, 1, 2, 0.08}, {76, 2, 2, 0.08},
        {74, 1, 2, 0.08}, {72, 1, 2, 0.08}, {69, 2, 2, 0.08},
        {67, 1, 2, 0.08}, {69, 1, 2, 0.08}, {72, 2, 2, 0.08},
        {76, 2, 2, 0.08}, {79, 1, 2, 0.08}, {76, 1, 2, 0.08},
        {74, 2, 2, 0.08}, {72, 1, 2, 0.08}, {74, 1, 2, 0.08},
        {76, 2, 2, 0.08},
        {72, 1, 2, 0.08}, {69, 1, 2, 0.08}, {67, 2, 2, 0.08},
        {69, 3, 2, 0.08}, {0, 1, 0, 0},
    };
    std::vector<Note> bass;
    const double roots[] = {45, 45, 41, 43, 45, 45, 41, 43}; // A A F G ×2
    for (double r : roots) {
        bass.push_back({r, 2, 1, 0.08});
        bass.push_back({r + 7, 2, 1, 0.06});
    }
    addNotes(p, 0, bpm, melody);
    addNotes(p, 0, bpm, bass);
    g_bgmStock = riff(p.s);
}

// ============================================================
// 地点专属 BGM（不同地点不同旋律，切换地点自动换曲）
// ============================================================

// 第一食堂：C 大调小圆舞曲，明快温饱感
static void buildCanteenBgm() {
    const double bpm = 104.0;
    const double bar = 3.0 * 60.0 / bpm; // 3/4 拍
    Pcm p;
    p.resize(static_cast<size_t>(8 * bar * kRate));
    std::vector<Note> melody = {
        {76, 1, 1, 0.09}, {79, 1, 1, 0.09}, {84, 1, 1, 0.09},
        {81, 1, 1, 0.09}, {77, 1, 1, 0.09}, {84, 1, 1, 0.09},
        {79, 1, 1, 0.09}, {76, 1, 1, 0.09}, {79, 1, 1, 0.09},
        {84, 2, 1, 0.09}, {0, 1, 0, 0},
        {81, 1, 1, 0.09}, {77, 1, 1, 0.09}, {74, 1, 1, 0.09},
        {79, 1, 1, 0.09}, {76, 1, 1, 0.09}, {72, 1, 1, 0.09},
        {74, 1, 1, 0.09}, {76, 1, 1, 0.09}, {79, 1, 1, 0.09},
        {72, 2, 1, 0.09}, {0, 1, 0, 0},
    };
    const double roots[] = {48, 53, 55, 48, 45, 53, 48, 48};
    std::vector<Note> bass;
    for (double r : roots) {
        bass.push_back({r, 2, 1, 0.07});
        bass.push_back({r + 7, 1, 1, 0.05});
    }
    addNotes(p, 0, bpm, melody);
    addNotes(p, 0, bpm, bass);
    g_bgmCanteen = riff(p.s);
}

// 教育超市：断奏轻快（短音符跳跳糖）
static void buildStoreBgm() {
    const double bpm = 112.0;
    const double bar = 4.0 * 60.0 / bpm;
    Pcm p;
    p.resize(static_cast<size_t>(8 * bar * kRate));
    std::vector<Note> melody;
    const double seq[] = {72, 76, 79, 76, 72, 76, 79, 84,
                          74, 77, 81, 77, 74, 77, 81, 86,
                          76, 79, 83, 79, 76, 79, 83, 88,
                          84, 79, 76, 72, 79, 76, 72, 67};
    for (int i = 0; i < 32; ++i)
        melody.push_back({seq[i], i % 8 == 7 ? 1.0 : 0.5, 1, 0.08});
    const double roots[] = {48, 50, 52, 48, 48, 50, 52, 53};
    std::vector<Note> bass;
    for (double r : roots) {
        bass.push_back({r, 2, 1, 0.06});
        bass.push_back({r + 12, 2, 1, 0.05});
    }
    addNotes(p, 0, bpm, melody);
    addNotes(p, 0, bpm, bass);
    g_bgmStore = riff(p.s);
}

// 图书馆：静谧稀疏（长音 + 大量留白，音量很低）
static void buildLibraryBgm() {
    const double bpm = 70.0;
    const double bar = 4.0 * 60.0 / bpm;
    Pcm p;
    p.resize(static_cast<size_t>(8 * bar * kRate));
    std::vector<Note> melody = {
        {60, 2, 0, 0.055}, {0, 1, 0, 0}, {64, 2, 0, 0.055}, {0, 1, 0, 0},
        {67, 2, 0, 0.055}, {0, 1, 0, 0}, {72, 2, 0, 0.055}, {0, 1, 0, 0},
        {71, 2, 0, 0.055}, {0, 1, 0, 0}, {67, 2, 0, 0.055}, {0, 1, 0, 0},
        {64, 2, 0, 0.055}, {0, 1, 0, 0}, {60, 3, 0, 0.055}, {0, 5, 0, 0},
    };
    addNotes(p, 0, bpm, melody);
    g_bgmLibrary = riff(p.s);
}

// 西门夜市：小调疾走 + 烟火气（方波快跑）
static void buildWestgateBgm() {
    const double bpm = 132.0;
    const double bar = 4.0 * 60.0 / bpm;
    Pcm p;
    p.resize(static_cast<size_t>(8 * bar * kRate));
    std::vector<Note> melody;
    const double run[] = {69, 72, 74, 76, 79, 76, 74, 72,
                          69, 72, 74, 79, 81, 79, 76, 74,
                          72, 74, 76, 79, 81, 84, 81, 79,
                          76, 74, 72, 69, 67, 69, 72, 74,
                          69, 72, 74, 76, 79, 76, 74, 72,
                          69, 72, 74, 79, 81, 79, 76, 74,
                          72, 76, 79, 84, 81, 79, 76, 74,
                          72, 69, 67, 69, 72, 74, 72, 69};
    for (int i = 0; i < 64; ++i)
        melody.push_back({run[i], 0.5, 2, 0.065});
    const double roots[] = {45, 45, 41, 43, 45, 45, 43, 41};
    std::vector<Note> bass;
    for (double r : roots) {
        bass.push_back({r, 2, 1, 0.07});
        bass.push_back({r + 7, 2, 1, 0.05});
    }
    addNotes(p, 0, bpm, melody);
    addNotes(p, 0, bpm, bass);
    g_bgmWestgate = riff(p.s);
}

// 大学生活动中心：电子琶音劲舞（方波 16 分音 + 稳贝斯）
static void buildClubBgm() {
    const double bpm = 128.0;
    const double bar = 4.0 * 60.0 / bpm;
    Pcm p;
    p.resize(static_cast<size_t>(8 * bar * kRate));
    // 每小节一个和弦：Am F C G ×2，琶音 [0,3,7,12] 半音循环
    const double bases[] = {69, 65, 72, 67, 69, 65, 72, 67};
    std::vector<Note> melody;
    for (int bar = 0; bar < 8; ++bar)
        for (int i = 0; i < 16; ++i) {
            const double semi[] = {0, 3, 7, 12};
            melody.push_back({bases[bar] + semi[i % 4] + (i >= 8 ? 12 : 0), 0.25, 2, 0.05});
        }
    const double roots[] = {45, 41, 48, 43, 45, 41, 48, 43};
    std::vector<Note> bass;
    for (double r : roots)
        for (int i = 0; i < 4; ++i) bass.push_back({r, 1, 1, 0.07});
    addNotes(p, 0, bpm, melody);
    addNotes(p, 0, bpm, bass);
    g_bgmClub = riff(p.s);
}

// 地点 → 音轨名（宿舍/未知地点用校园默认主题）
static const char* trackForLocation(const std::string& locId) {
    if (locId == "canteen") return "canteen";
    if (locId == "store") return "store";
    if (locId == "library") return "library";
    if (locId == "westgate") return "westgate";
    if (locId == "club") return "club";
    return "campus"; // dorm 与兜底
}

static void play(const std::string& name) {
    if (!g_ready || g_muted) return;
    auto it = g_sfx.find(name);
    if (it == g_sfx.end()) return;
    PlaySoundW(reinterpret_cast<LPCWSTR>(it->second.data()), nullptr,
               SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

static DWORD volumeWord() {
    static const DWORD tbl[] = {0x00000000, 0x40004000, 0x66666666, 0x99999999, 0xcccccccc};
    const int lvl = g_volume < 0 ? 0 : (g_volume > 4 ? 4 : g_volume);
    return tbl[lvl];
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
    waveOutSetVolume(g_hWave, volumeWord());
    ZeroMemory(&g_hdr, sizeof(g_hdr));
    g_hdr.lpData = reinterpret_cast<LPSTR>(g_bgm.data());
    g_hdr.dwBufferLength = static_cast<DWORD>(g_bgm.size());
    g_hdr.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
    g_hdr.dwLoops = 0xFFFFFFFF;
    waveOutPrepareHeader(g_hWave, &g_hdr, sizeof(g_hdr));
    if (g_muted) waveOutPause(g_hWave);
    waveOutWrite(g_hWave, &g_hdr, sizeof(g_hdr));
    return true;
}

// 音轨名 → 缓冲（campus=宿舍/校园默认主题；其余为各地点专属主题）
static const std::vector<BYTE>& bgmBuffer(const std::string& name) {
    if (name == "stock") return g_bgmStock;
    if (name == "canteen") return g_bgmCanteen;
    if (name == "store") return g_bgmStore;
    if (name == "library") return g_bgmLibrary;
    if (name == "westgate") return g_bgmWestgate;
    if (name == "club") return g_bgmClub;
    return g_bgm;
}

// 音轨切换（同名跳过）：无论音频是否就绪都记录当前音轨名，
// 就绪且设备可用时热切换 waveOut 缓冲（地点/炒股主题）
static void switchTrack(const std::string& name) {
    if (name == g_currentTrack) return;
    g_currentTrack = name;
    if (!g_ready || !g_hWave) return;
    const std::vector<BYTE>& buf = bgmBuffer(name);
    if (buf.empty()) return;
    waveOutReset(g_hWave);
    waveOutUnprepareHeader(g_hWave, &g_hdr, sizeof(g_hdr));
    ZeroMemory(&g_hdr, sizeof(g_hdr));
    g_hdr.lpData = reinterpret_cast<LPSTR>(const_cast<BYTE*>(buf.data()));
    g_hdr.dwBufferLength = static_cast<DWORD>(buf.size());
    g_hdr.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
    g_hdr.dwLoops = 0xFFFFFFFF;
    waveOutPrepareHeader(g_hWave, &g_hdr, sizeof(g_hdr));
    if (g_muted) waveOutPause(g_hWave);
    waveOutWrite(g_hWave, &g_hdr, sizeof(g_hdr));
}

// R5：音量档位 0..4（静音仍用独立开关）
static void setVolume(int lvl) {
    g_volume = lvl < 0 ? 0 : (lvl > 4 ? 4 : lvl);
    if (g_hWave && !g_muted) waveOutSetVolume(g_hWave, volumeWord());
}

static void setMuted(bool m) {
    g_muted = m;
    if (!g_hWave) return;
    if (m) waveOutPause(g_hWave);
    else { waveOutSetVolume(g_hWave, volumeWord()); waveOutRestart(g_hWave); }
}

// 配乐为单声道 22050 Hz / 16 位 PCM，播放缓冲只保留 WAV 的采样数据。
static void loadLoop(const std::filesystem::path& dir, const char* name,
                     std::vector<BYTE>& pcm, void (*fallback)()) {
    std::ifstream file(dir / (std::string(name) + ".wav"), std::ios::binary | std::ios::ate);
    if (file && file.tellg() > 44 && file.tellg() <= 16 * 1024 * 1024) {
        const auto length = static_cast<size_t>(file.tellg());
        file.seekg(0);
        std::array<BYTE,44> h{};
        file.read(reinterpret_cast<char*>(h.data()), h.size());
        auto word = [&](int i) { return h[i] | (h[i+1] << 8); };
        auto dword = [&](int i) { return unsigned(word(i)) | (unsigned(word(i+2)) << 16); };
        if (file && !memcmp(h.data(), "RIFF", 4) && !memcmp(h.data()+8, "WAVEfmt ", 8) &&
            dword(16)==16 && word(20)==1 && word(22)==1 && dword(24)==kRate &&
            word(32)==2 && word(34)==16 && !memcmp(h.data()+36, "data", 4) &&
            dword(40)==length-44 && length%2==0) {
            pcm.resize(length-44);
            if (file.read(reinterpret_cast<char*>(pcm.data()), pcm.size())) return;
        }
    }
    fallback();
    pcm.erase(pcm.begin(),pcm.begin()+44); // bundled synthesizer also produces a WAV header
}

static void init(const std::filesystem::path& dir) {
    if (g_ready) return;
    buildSfx();
    loadLoop(dir, "dorm", g_bgm, buildBgm);
    loadLoop(dir, "stock", g_bgmStock, buildStockBgm);
    loadLoop(dir, "canteen", g_bgmCanteen, buildCanteenBgm);
    loadLoop(dir, "store", g_bgmStore, buildStoreBgm);
    loadLoop(dir, "library", g_bgmLibrary, buildLibraryBgm);
    loadLoop(dir, "westgate", g_bgmWestgate, buildWestgateBgm);
    loadLoop(dir, "club", g_bgmClub, buildClubBgm);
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
    B_C_HELP, B_C_TITLE, B_C_MUTE, B_C_LOG,
    B_TRAVEL_LOC, // arg=地点下标
    B_MK_BUY1, B_MK_BUY10, B_MK_MAX, B_MK_SELL, // arg=商品行
    B_BACK, B_SCROLL,
    B_ACH_CODE, B_ACH_REDEEM, B_ACH_CANCEL,
    B_SO_OPT, B_SO_GIFT, // arg=选项下标
    B_ST_B1, B_ST_B10, B_ST_BALL, B_ST_SELL, B_ST_LEV, B_ST_LEARN, B_ST_CAFF, B_ST_BARS,
    B_ST_PERCENT, B_ST_SCENARIO, B_ST_FOCUS,
    B_ST_INPUT, B_ST_BACKSPACE, B_ST_CLEAR, B_ST_BUYCUSTOM, // R14：自定义金额输入
    B_CONFIRM_OK, B_CONFIRM_CANCEL, // R13：确认弹窗
    B_SL_SLOT, // arg=槽位
    B_SL_DEL,  // arg=槽位（R7：删除存档）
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
    // 注册并绘制一个按钮；hover 增亮；sub 非空时显示两行（主标签 + 副标签）
    void button(int x, int y, int w, int h, const std::string& label,
                int code, int arg = 0, bool enabled = true, int tone = C_BTN,
                const std::string& sub = "") {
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
        if (sub.empty()) {
            TextOutW(dc, x + (w - sz.cx) / 2, y + (h - sz.cy) / 2, b.label.c_str(),
                     static_cast<int>(b.label.size()));
        } else { // R8：主标签 + 副标签（耗时/体力提示）
            TextOutW(dc, x + (w - sz.cx) / 2, y + 5, b.label.c_str(),
                     static_cast<int>(b.label.size()));
            SelectObject(dc, fS);
            SetTextColor(dc, enabled ? kPal[C_DIM] : RGB(70, 78, 92));
            const std::wstring subW = toW(sub);
            GetTextExtentPoint32W(dc, subW.c_str(), static_cast<int>(subW.size()), &sz);
            TextOutW(dc, x + (w - sz.cx) / 2, y + h - 23, subW.c_str(),
                     static_cast<int>(subW.size()));
        }
        if (btns) {
            RECT clip{};
            if (GetClipBox(dc, &clip) != ERROR && IntersectRect(&b.rc, &b.rc, &clip))
                btns->push_back(b);
        }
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

enum Screen { SC_TITLE, SC_CAMPUS, SC_TRAVEL, SC_MARKET, SC_INV, SC_SOCIAL, SC_STOCK, SC_SAVELOAD, SC_ACH, SC_HELP, SC_LOG };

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
        : cfg(dataDir), rng(seed), saves(saveDir), saveDir_(saveDir) {}

    // ---- R6：GUI 配置持久化（静音/音量/K 线根数），损坏或缺失按默认处理 ----
    void saveGuiConfig() {
        try {
            ju::saveFile(saveDir_ + "/gui_config.json",
                         Json{{"muted", audio::g_muted},
                              {"volume", audio::g_volume},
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
    void syncBgmToLocation() {
        if (!ctx || sc == SC_STOCK) return;
        audio::switchTrack(audio::trackForLocation(ctx->locationId));
    }

    // ---- 流程（与 Game.cpp 同一套编排） ----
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
        for (const GameEvent* ev : ctx->events->fixedForWeek(1, *ctx)) evQueue_.push_back(ev);
        audio::play("settle");
        syncBgmToLocation(); // 开局在宿舍 → 校园主题
        popNextEvent();
    }

    bool loadGame(int slot, std::string& err) {
        Json data = saves.load(slot, &err);
        if (data.is_null()) return false;
        // R17：坏档回滚 —— 读档前快照当前对局，解析中途抛异常则完整还原
        const bool hadCtx = ctx != nullptr;
        Json snapshot = hadCtx ? ctx->toJson() : Json();
        Json rngJson = data.contains("rng") ? data["rng"] : Json();
        try {
            if (!ctx) ctx = std::make_unique<GameContext>(cfg, rng, bus);
            ctx->loadFromJson(data);
            if (!rngJson.is_null()) rng.fromJson(rngJson);
            evQueue_.clear();
            evCur_ = nullptr;
            repActive_ = false;
            ending_ = nullptr;
            endingPage_ = 0;
            endAfterRep_ = false;
            sc = SC_CAMPUS;
            syncBgmToLocation(); // 读档后按存档地点换曲
            if (ctx->storyEnded()) {
                decideEnding();
            } else if (slot == SaveManager::kAutoSlot) {
                for (const auto* ev : ctx->events->fixedForWeek(ctx->time->week(), *ctx))
                    evQueue_.push_back(ev);
                popNextEvent();
            }
            return true;
        } catch (const std::exception& e) {
            err = std::string("读档失败: ") + e.what();
            if (hadCtx) {
                try {
                    ctx->loadFromJson(snapshot); // 回滚到读档前状态
                } catch (...) { /* 双重失败：保持现状，UI 显示错误即可 */ }
            } else {
                ctx.reset(); // 没有旧局可回滚 → 干净回到标题
                sc = SC_TITLE;
            }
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
        data["meta"]["skill"] = ctx->player->stockSkill(); // R15：摘要显示股力
        return saves.save(slot, data, &err);
    }

    void performAction(std::unique_ptr<ICommand> cmd) {
        GameContext* c = ctx.get();
        if (!c || !cmd || modalActive()) return;
        ActionOutcome out = Session::runAction(*c, *cmd);
        c->lastFeedback = out.result.msg;
        pushMsg(out.result.msg); // R3：消息日志
        audio::play(out.result.ok ? "click" : "error");
        if (out.event) evQueue_.push_back(out.event);
        checkBankruptcy();
        for (const auto& name : c->checkAchievements()) {
            c->lastFeedback += "\n🏆 成就解锁：" + name;
            pushMsg("🏆 成就解锁：" + name);
            audio::play("achieve");
        }
        if (out.weekAdvanced) requestEndWeek();
        syncBgmToLocation(); // 移动/昏迷回宿舍等地点变化 → 换地点主题
        stockNoticeSfx();    // R19：熔断/爆仓/快讯音效
        popNextEvent();
    }

    void checkBankruptcy() {
        GameContext* c = ctx.get();
        if (!c || endingActive()) return;
        if (!c->time->isSemesterOver() && c->storyEnded()) {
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
        resetScroll();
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
        resetScroll();
        audio::play("settle");
        std::string err;
        saveGame(SaveManager::kAutoSlot, err); // 每周日自动存档
        if (c->storyEnded()) {
            endAfterRep_ = true; // 周报关闭后进入结局
        } else {
            for (const GameEvent* ev : c->events->fixedForWeek(c->time->week(), *c))
                evQueue_.push_back(ev);
        }
    }

    void popNextEvent() {
        if (evCur_ || repActive_ || endingActive() || !ctx) return;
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
    bool stockBuy(int yuan) {
        GameContext* c = ctx.get();
        if (!c) return false;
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
        TradeResult r = c->stock->sellAll(*c);
        stFeedback_ = r.msg;
        pushMsg(r.msg);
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
            pushMsg("🏆 成就解锁：" + name);
            audio::play("achieve");
        }
        stFeedback_ = out.result.msg;
        pushMsg(out.result.msg);
        stockNoticeSfx(); // 学股市走 K 线 → 可能触发熔断/庄家播报
        if (out.weekAdvanced) requestEndWeek();
        popNextEvent();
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
        const int yuan = std::atoi(inputStr_.c_str());
        if (yuan <= 0) {
            stFeedback_ = "金额要是正整数。";
            return;
        }
        if (!stockBuy(yuan)) return;
        inputActive_ = false;
        inputStr_.clear();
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
                qty = c->trade->maxBuyQuantity(*c, goodsId);
            } else {
                const Inventory::Item* item = c->player->inventory().find(goodsId);
                qty = item ? item->qty : 0;
            }
        }
        TradeResult r = isBuy ? c->trade->buy(*c, goodsId, qty)
                              : c->trade->sell(*c, goodsId, qty);
        mkFeedback_ = r.msg;
        pushMsg(r.msg); // R3：消息日志
        audio::play(r.ok ? (isBuy ? "buy" : "coin") : "error");
        std::string faintMsg;
        if (c->handleFaintAndAdvance(faintMsg)) requestEndWeek(); // 交易跨过周日凌晨
        if (!faintMsg.empty()) mkFeedback_ = faintMsg;
        if (repActive_ || endingActive()) return;
        for (const auto& name : c->checkAchievements()) {
            mkFeedback_ += "\n🏆 成就解锁：" + name;
            audio::play("achieve");
        }
        syncBgmToLocation(); // 昏迷送回宿舍等地点变化 → 换地点主题
    }
};

// ============================================================
// 绘制
// ============================================================
static GuiApp* g_app = nullptr;
static SceneTextures scenes;
static void drawBackdrop(Canvas& cv) {
    const std::string id = g_app->ctx ? g_app->ctx->locationId : "westgate";
    if (!scenes.draw(cv.dc,id,ui::kW,ui::kH))
        cv.fill(RECT{0,0,ui::kW,ui::kH},kPal[C_BG]);
}
static std::vector<ui::Btn> g_btns;
static HWND g_hwnd = nullptr;
static HDC g_memDC = nullptr;
static HBITMAP g_memBmp = nullptr;
static HFONT g_fS, g_fM, g_fL, g_fXL;
static bool g_frameDirty = true;

static void invalidate() {
    g_frameDirty = true;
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
    const std::string clock = "第" + std::to_string(c->time->week()) + "周 " +
                              c->time->dayName() + " " + c->time->clockText();
    // R8：22:00 后（含凌晨）时钟变红并提示该睡觉了
    const bool lateNight = c->time->hour() >= 22;
    cv.textN(x, 14, clock, lateNight ? kPal[ui::C_RED] : kPal[ui::C_TEXT], cv.fM);
    x += cv.textW(toW(clock), cv.fM) + 12;
    if (lateNight) {
        cv.textN(x, 14, "⚠ 快去睡觉！", kPal[ui::C_RED], cv.fM);
        x += cv.textW(L"⚠ 快去睡觉！", cv.fM) + 12;
    }
    const bool rain = c->time->weather() == 1;
    cv.textN(x, 14, rain ? "雨" : "晴", rain ? kPal[ui::C_CYAN] : kPal[ui::C_YELLOW], cv.fM);
    x += 40;
    // 体力条（R8：按比例分级变色 绿/黄/红）
    const double ratio = c->player->energy().max() > 0
                             ? static_cast<double>(c->player->energy().get()) / c->player->energy().max()
                             : 0.0;
    const COLORREF stamCol = ratio >= 0.6 ? kPal[ui::C_GREEN]
                                           : (ratio >= 0.3 ? kPal[ui::C_YELLOW] : kPal[ui::C_RED]);
    cv.bar(x, 18, 120, 16, ratio, stamCol);
    std::string stam = "体力 " + std::to_string(c->player->energy().get()) + "/" +
                       std::to_string(c->player->energy().max());
    // 低体力时交替显示数值与提醒。
    const bool blink = c->player->energy().get() < 20 && (GetTickCount() / 500) % 2 == 0;
    cv.textN(x, 38, blink ? "⚠ 体力告急！快去睡觉" : stam,
             blink ? kPal[ui::C_RED] : kPal[ui::C_DIM], cv.fS);
    x += 140;
    std::string right = "平时分 " + std::to_string(c->player->studyScore()) +
                        " · 股力 " + std::to_string(c->player->stockSkill()) +
                        " · 背包 " + std::to_string(c->player->inventory().usedSlots()) + "/" +
                        std::to_string(c->player->inventory().capacity());
    cv.textN(x, 14, right, kPal[ui::C_TEXT], cv.fM);
    // 静音按钮（右上角；R5 显示音量档位）
    const std::string muteLabel = audio::g_muted
                                      ? "♪ 已静音 (M)"
                                      : "♪ 音量" + std::to_string(audio::g_volume) + "/4 (M)";
    cv.button(ui::kW - 120, 14, 96, 30, muteLabel, B_C_MUTE, 0, true, ui::C_BTN);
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
    scenes.drawLogo(cv.dc, ui::kW - 53, 46);

    // R8：装饰边框（金色外框 + 暗色内框）
    {
        RECT outer{24, 24, ui::kW - 24, ui::kH - 24};
        HBRUSH b = CreateSolidBrush(kPal[ui::C_GOLD]);
        FrameRect(cv.dc, &outer, b);
        DeleteObject(b);
        RECT inner{30, 30, ui::kW - 30, ui::kH - 30};
        b = CreateSolidBrush(RGB(60, 66, 88));
        FrameRect(cv.dc, &inner, b);
        DeleteObject(b);
    }
    cv.text((ui::kW - cv.textW(L"《黄埔江上又一人》", cv.fXL)) / 2, 120,
            L"《黄埔江上又一人》", kPal[ui::C_TITLE], cv.fXL);
    cv.text((ui::kW - cv.textW(L"· 校 园 浮 生 录 ·", cv.fL)) / 2, 185,
            L"· 校 园 浮 生 录 ·", kPal[ui::C_CYAN], cv.fL);
    cv.text((ui::kW - cv.textW(L"别人向东追日出，你向西赶日落。", cv.fM)) / 2, 240,
            L"别人向东追日出，你向西赶日落。", kPal[ui::C_TEXT], cv.fM);
    cv.text((ui::kW - cv.textW(L"三千元生活费，十八周校园生意。", cv.fM)) / 2, 268,
            L"三千元生活费，十八周校园生意。", kPal[ui::C_DIM], cv.fM);
    int bx = (ui::kW - 280) / 2;
    cv.button(bx, 340, 280, 52, "新学期开始", B_TITLE_NEW, 0, true, ui::C_BTN);
    cv.button(bx, 404, 280, 52, "读取存档", B_TITLE_LOAD);
    cv.button(bx, 468, 280, 52, "玩法说明", B_TITLE_HELP);
    cv.button(bx, 532, 280, 52, "退出", B_TITLE_EXIT);
    cv.text((ui::kW - cv.textW(L"v1.3.0 · 校园经营与模拟交易", cv.fS)) / 2,
            640, L"v1.3.0 · 校园经营与模拟交易",
            kPal[ui::C_DIM], cv.fS);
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
    // R3：反馈区显示最近 4 条消息日志（新消息在下）
    {
        const int maxLines = 4;
        std::vector<std::wstring> shown;
        for (auto it = app.msgLog_.rbegin(); it != app.msgLog_.rend() && static_cast<int>(shown.size()) < maxLines; ++it) {
            for (auto& w : cv.wrap(toW(*it), ui::kW - 88, cv.fM)) {
                shown.push_back(w);
                if (static_cast<int>(shown.size()) >= maxLines) break;
            }
            if (static_cast<int>(shown.size()) >= maxLines) break;
        }
        int ln = 0;
        for (auto rit = shown.rbegin(); rit != shown.rend(); ++rit, ++ln)
            cv.text(40, y + 8 + ln * 22, *rit, ln == 0 ? kPal[ui::C_CYAN] : kPal[ui::C_DIM], cv.fM);
        if (app.msgLog_.empty())
            cv.text(40, y + 8, L"移动、交易与学习的记录会显示在这里。",
                    kPal[ui::C_DIM], cv.fM);
    }
    y += 112;
    // 按钮网格（2 行 × 6 + 1 行）
    const int bw = 148, bh = 46, gap = 12;
    int gx = 28, gy = y;
    std::string socialLabel = "社交";
    if (loc && !loc->npcId.empty() && c->config.npc(loc->npcId))
        socialLabel = "社交(" + c->config.npc(loc->npcId)->name + ")";
    // R8：副标签标注每个行动的耗时/体力（雨天移动额外提示）
    const std::string moveSub = std::to_string(c->config.balance().moveHours) + "小时·" +
                                std::to_string(c->config.balance().moveStamina) + "体力" +
                                (c->time->weather() == 1
                                     ? " +雨" + std::to_string(c->config.balance().rainMoveStaminaExtra)
                                     : "");
    cv.button(gx, gy, bw, bh, "移动", B_C_MOVE, 0, true, ui::C_BTN, moveSub);
    cv.button(gx + (bw + gap), gy, bw, bh, "市场", B_C_MARKET, 0, true, ui::C_BTN, "买卖 1小时/趟");
    cv.button(gx + 2 * (bw + gap), gy, bw, bh, "打工", B_C_WORK, 0, true, ui::C_BTN,
              std::to_string(c->config.balance().workHours) + "小时班");
    cv.button(gx + 3 * (bw + gap), gy, bw, bh, "学习", B_C_STUDY, 0, true, ui::C_BTN,
              std::to_string(c->config.balance().studyHours) + "小时·" +
                  std::to_string(c->config.balance().studyStamina) + "体力 +3分");
    cv.button(gx + 4 * (bw + gap), gy, bw, bh, socialLabel, B_C_SOCIAL, 0, true, ui::C_BTN,
              std::to_string(c->config.balance().socialHours) + "小时·" +
                  std::to_string(c->config.balance().socialStamina) + "体力");
    cv.button(gx + 5 * (bw + gap), gy, bw, bh, "睡觉", B_C_SLEEP, 0, true, ui::C_BTN,
              "睡到次日 8 点 · 恢复体力");
    gy += bh + gap;
    cv.button(gx, gy, bw, bh, "背包", B_C_INV);
    cv.button(gx + (bw + gap), gy, bw, bh, "快进到周日", B_C_FINISH, 0, true, ui::C_BTN,
              "逐日睡到周日结算");
    cv.button(gx + 2 * (bw + gap), gy, bw, bh, "存档", B_C_SAVE);
    cv.button(gx + 3 * (bw + gap), gy, bw, bh, "读档", B_C_LOAD);
    cv.button(gx + 4 * (bw + gap), gy, bw, bh, "炒股", B_C_STOCK, 0, true, ui::C_BTN,
              "行情、持仓与下单试算");
    cv.button(gx + 5 * (bw + gap), gy, bw, bh, "成就", B_C_ACH);
    gy += bh + gap;
    cv.button(gx, gy, bw, bh, "玩法说明", B_C_HELP);
    cv.button(gx + (bw + gap), gy, bw, bh, "回到标题", B_C_TITLE);
    cv.button(gx + 2 * (bw + gap), gy, bw, bh, "消息日志", B_C_LOG);
    RECT hint{0, ui::kH - 30, ui::kW, ui::kH};
    cv.fill(hint, kPal[ui::C_PANEL]);
    cv.text(24, ui::kH - 26, L"鼠标点击按钮 · M 静音 · 24:00 后记得回宿舍睡觉，熬过凌晨 2 点会昏迷",
            kPal[ui::C_DIM], cv.fS);
}

template <class Draw>
static void drawScrollable(Canvas& cv, const RECT& area, int contentHeight, Draw draw) {
    GuiApp& app = *g_app;
    const int height = area.bottom - area.top;
    app.scrollPage_ = std::max(1, height - 32);
    app.scrollLimit_ = std::max(0, contentHeight - height);
    app.scrollOffset_ = std::clamp(app.scrollOffset_, 0, app.scrollLimit_);
    const int state = SaveDC(cv.dc);
    if (!state) return;
    IntersectClipRect(cv.dc, area.left, area.top, area.right, area.bottom);
    draw(area.top - app.scrollOffset_);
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
    cv.textN(28, 84, "去哪儿？（移动耗 " + std::to_string(c->config.balance().moveStamina) +
             " 点体力 · " + std::to_string(c->config.balance().moveHours) + " 小时；雨天额外耗体力）",
             kPal[ui::C_TITLE], cv.fL);
    const auto& locations = c->config.locations();
    drawScrollable(cv, RECT{28, 136, 972, 624}, static_cast<int>(locations.size()) * 54, [&](int y) {
        int i = 0;
        for (const auto& l : locations) {
            bool here = l.id == c->locationId;
            std::string label = (here ? "→ " : "  ") + l.name + "  " + l.desc;
            cv.button(28, y, 944, 46, label, here ? B_NONE : B_TRAVEL_LOC, i, !here,
                      ui::C_BTN);
            y += 54;
            ++i;
        }
    });
    drawListFooter(cv);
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
    cv.text(x + 380, y, L"可买", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 427, y, L"库存", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 460, y, L"趋势", kPal[ui::C_DIM], cv.fS);
    cv.text(x + 510, y, L"备注", kPal[ui::C_DIM], cv.fS);
    const auto listings = c->market->listAt(c->locationId);
    const int tableBottom = 560;
    drawScrollable(cv, RECT{32, y + 24, 968, tableBottom}, static_cast<int>(listings.size()) * 34, [&](int y) {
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
            const int held = item ? item->qty : 0;
            if (held > 0 && item) {
                // R1：持有 + 浮动盈亏（按本地卖价 - 加权均价）
                const double raw = (static_cast<double>(li.sellPrice) - item->avgCost) * held;
                const long long diff = static_cast<long long>(raw >= 0 ? raw + 0.5 : raw - 0.5);
                const std::string heldStr = std::to_string(held) + "(" + (diff >= 0 ? "+" : "") +
                                            std::to_string(diff) + ")";
                cv.textN(x + 310, y + 8, heldStr,
                         diff >= 0 ? kPal[ui::C_GREEN] : kPal[ui::C_RED], cv.fM);
            } else {
                cv.text(x + 310, y + 8, L"0", kPal[ui::C_DIM], cv.fM);
            }
            if (li.canBuy) {
                cv.textN(x + 380, y + 8, std::to_string(li.quotaLeft), kPal[ui::C_TEXT], cv.fM);
                cv.textN(x + 427, y + 8, std::to_string(li.stockLeft), kPal[ui::C_TEXT], cv.fM);
            } else {
                cv.text(x + 380, y + 8, L"—", kPal[ui::C_DIM], cv.fM);
                cv.text(x + 427, y + 8, L"—", kPal[ui::C_DIM], cv.fM);
            }
            std::string arrow = c->market->trendArrow(c->locationId, li.goods->id);
            bool up = arrow.size() >= 3 && static_cast<unsigned char>(arrow[2]) == 0xB2;
            cv.textN(x + 460, y + 8, arrow.empty() ? "─" : arrow,
                     up ? kPal[ui::C_UP] : (arrow.empty() ? kPal[ui::C_DIM] : kPal[ui::C_DOWN]), cv.fM);
            std::string note;
            if (!li.canBuy) note = "仅可卖出";
            else if (li.stockLeft == 0) note = "暂时售罄";
            else if (li.quotaLeft == 0) note = "今日限购完";
            else if (special) note = "★特惠";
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
    });
    drawFeedback(cv, 32, tableBottom + 10, ui::kW - 80, app.mkFeedback_, 3);
    drawListFooter(cv);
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
        const auto& items = c->player->inventory().items();
        drawScrollable(cv, RECT{32, y + 26, 968, 624}, static_cast<int>(items.size()) * 32, [&](int y) {
            int row = 0;
            for (const auto& item : items) {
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
        });
    }
    drawListFooter(cv);
}

static void drawSocial(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    if (app.soNpcName_.empty()) {
        cv.textN(28, 84, "社交", kPal[ui::C_TITLE], cv.fL);
        drawFeedback(cv, 32, 130, ui::kW - 80, app.soFeedback_, 2);
        cv.textN(28, 216, c->events->relayHint(*c), kPal[ui::C_TITLE], cv.fM);
        cv.textN(28, 254, "去宿舍找阿灿，图书馆找陈默，活动中心找罗露西。", kPal[ui::C_TEXT], cv.fM);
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
    cv.textN(28, 446, c->events->storyHint(app.soNpc_, *c), kPal[ui::C_TITLE], cv.fM);
    cv.textN(28, 520, c->events->relayHint(*c), kPal[ui::C_CYAN], cv.fM);
    cv.textN(28, 482, c->config.npc(app.soNpc_)->intro, kPal[ui::C_TEXT], cv.fM);
    if (!app.soFeedback_.empty()) drawFeedback(cv, 32, ui::kH - 100, ui::kW - 80, app.soFeedback_, 2);
    cv.button(28, ui::kH - 52, 160, 40, "返回 (ESC)", B_BACK);
}

// R17：十字光标需要的全局鼠标坐标（WM_MOUSEMOVE 更新）
static POINT g_mousePos{-1, -1};
static constexpr RECT kStockChart{28, 80, 648, 390};
static constexpr RECT kCrosshairArea{kStockChart.left, kStockChart.top + 52,
                                    kStockChart.right - 57, kStockChart.bottom - 11};

static void drawStockChart(Canvas& cv) {
    const RECT area = kStockChart;
    GameContext* c = g_app->ctx.get();
    const auto& bars = c->stock->bars();
    cv.panel(area);
    if (bars.size() < 2) {
        cv.textN(area.left+22,area.top+25,"浦江文旅（SHU）    开盘价 ¥" + fmtPrice(c->stock->price()),kPal[C_TITLE],cv.fL);
        cv.textN(area.left+22,area.top+92,"等待第一根 K 线",kPal[C_TEXT],cv.fM);
        cv.textN(area.left+22,area.top+124,"移动、学习或打工会推进行情。买卖只消耗体力。",kPal[C_DIM],cv.fM);
        cv.textN(area.left+22,area.top+161,"先选一档本金，在右下角看预计股数、扣款和费用。",kPal[C_CYAN],cv.fS);
        return;
    }
    const int kShow = g_app->chartBars_;
    const int kMaxShow = std::min(kShow, static_cast<int>(bars.size()));
    std::size_t start = bars.size() > static_cast<std::size_t>(kMaxShow)
                            ? bars.size() - static_cast<std::size_t>(kMaxShow)
                            : 0;
    double lo = bars[start].l, hi = bars[start].h;
    for (std::size_t i = start; i < bars.size(); ++i) {
        lo = std::min(lo, bars[i].l);
        hi = std::max(hi, bars[i].h);
    }
    const double avg = c->stock->shares() > 0 ? c->stock->avgCost() : 0.0;
    const double cur = c->stock->price();
    if (avg > 0) { lo = std::min(lo, avg); hi = std::max(hi, avg); }
    if (hi - lo < 1e-9) hi = lo + 1.0;
    const double pad = (hi - lo) * 0.06;
    lo -= pad;
    hi += pad;
    // R2：底部预留成交量区（无成交量数据的旧档自动隐藏）
    double maxV = 0;
    for (std::size_t i = start; i < bars.size(); ++i) maxV = std::max(maxV, bars[i].v);
    const bool hasVol = maxV > 0;
    const int volH = hasVol ? 56 : 0;
    const int volTop = area.bottom - 10 - volH;
    const int plotTop = kCrosshairArea.top;
    const int chartH = volTop - plotTop - 6;
    auto yOf = [&](double p) {
        return plotTop + static_cast<int>((hi - p) / (hi - lo) * chartH);
    };
    // 横向网格 + 价格标签
    for (int g = 0; g <= 4; ++g) {
        double p = hi - (hi - lo) * g / 4.0;
        int y = yOf(p);
        HPEN pen = CreatePen(PS_DOT, 1, RGB(48, 56, 74));
        auto previousPen = SelectObject(cv.dc, pen);
        MoveToEx(cv.dc, area.left + 8, y, nullptr);
        LineTo(cv.dc, area.right - 58, y);
        SelectObject(cv.dc, previousPen);
        DeleteObject(pen);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%.1f", p);
        cv.textN(area.right - 54, y - 8, buf, kPal[ui::C_DIM], cv.fS);
    }
    // R12：历史最高/最低虚线（全量 K 线范围，超出可视区间自动隐藏）
    double hiAll = bars[0].h, loAll = bars[0].l;
    for (const auto& b : bars) {
        hiAll = std::max(hiAll, b.h);
        loAll = std::min(loAll, b.l);
    }
    auto dashLine = [&](double p, COLORREF col, const std::string& tag) {
        if (p < lo || p > hi) return;
        HPEN pen = CreatePen(PS_DASH, 1, col);
        auto previousPen = SelectObject(cv.dc, pen);
        int y = yOf(p);
        MoveToEx(cv.dc, area.left + 8, y, nullptr);
        LineTo(cv.dc, area.right - 58, y);
        SelectObject(cv.dc, previousPen);
        DeleteObject(pen);
        cv.textN(area.left + 8, y - 16, tag + " " + fmtPrice(p), col, cv.fS);
    };
    if (hiAll > bars[start].h + 1e-9) dashLine(hiAll, kPal[ui::C_GOLD], "历史高");
    if (loAll < bars[start].l - 1e-9) dashLine(loAll, kPal[ui::C_CYAN], "历史低");
    // 蜡烛（统计涨跌根数）
    const int bw = (area.right - area.left - 70) / kMaxShow;
    int upCount = 0, downCount = 0;
    std::size_t idx = 0;
    for (std::size_t i = start; i < bars.size(); ++i, ++idx) {
        const StockBar& b = bars[i];
        const bool up = b.c >= b.o;
        if (up) ++upCount; else ++downCount;
        const COLORREF col = kPal[up ? ui::C_UP : ui::C_DOWN];
        const int x = area.left + 12 + static_cast<int>(idx) * bw + bw / 2;
        HPEN pen = CreatePen(PS_SOLID, 1, col);
        HBRUSH br = CreateSolidBrush(col);
        auto oldPen = SelectObject(cv.dc, pen);
        MoveToEx(cv.dc, x, yOf(b.h), nullptr);
        LineTo(cv.dc, x, yOf(b.l));
        int yTop = yOf(std::max(b.o, b.c));
        int yBot = yOf(std::min(b.o, b.c));
        if (yBot - yTop < 1) yBot = yTop + 1;
        RECT body{x - bw / 2 + 1, yTop, x + bw / 2 - 1, yBot};
        FillRect(cv.dc, &body, br);
        SelectObject(cv.dc,oldPen);
        DeleteObject(pen);
        DeleteObject(br);
    }
    // R3：均线 MA5/MA10/MA20（折线）
    auto drawMa = [&](int n, COLORREF col) {
        HPEN pen = CreatePen(PS_SOLID, 1, col);
        auto op = SelectObject(cv.dc, pen);
        bool started = false;
        for (std::size_t i = start; i < bars.size(); ++i) {
            if (i + 1 < static_cast<std::size_t>(n)) continue;
            double sum = 0;
            for (std::size_t k = i + 1 - n; k <= i; ++k) sum += bars[k].c;
            const double ma = sum / n;
            const int x = area.left + 12 + static_cast<int>(i - start) * bw + bw / 2;
            const int y = yOf(ma);
            if (!started) { MoveToEx(cv.dc, x, y, nullptr); started = true; }
            else LineTo(cv.dc, x, y);
        }
        SelectObject(cv.dc, op);
        DeleteObject(pen);
    };
    drawMa(5, RGB(240, 200, 90));
    drawMa(10, RGB(220, 120, 230));
    drawMa(20, RGB(96, 210, 230));
    // R2：成交量柱（底部区域）
    if (hasVol) {
        for (std::size_t i = start; i < bars.size(); ++i) {
            const StockBar& b = bars[i];
            const int x = area.left + 12 + static_cast<int>(i - start) * bw;
            const int vh = static_cast<int>(b.v / maxV * (volH - 14));
            RECT vb{x + 1, area.bottom - 10 - vh, x + bw - 1, area.bottom - 10};
            HBRUSH br = CreateSolidBrush(b.c >= b.o ? RGB(150, 70, 66) : RGB(56, 120, 80));
            FillRect(cv.dc, &vb, br);
            DeleteObject(br);
        }
        cv.textN(area.left + 10, volTop - 2, "成交量", kPal[ui::C_DIM], cv.fS);
    }
    // 均价线（持仓时）
    if (avg > 0) {
        HPEN pen = CreatePen(PS_DASH, 1, kPal[ui::C_GOLD]);
        auto previousPen = SelectObject(cv.dc, pen);
        int y = yOf(avg);
        MoveToEx(cv.dc, area.left + 8, y, nullptr);
        LineTo(cv.dc, area.right - 58, y);
        SelectObject(cv.dc, previousPen);
        DeleteObject(pen);
        cv.textN(area.left + 138, y - 16, "均价 " + fmtPrice(avg), kPal[ui::C_GOLD], cv.fS);
    }
    // 现价虚线（青色）
    {
        HPEN pen = CreatePen(PS_DASH, 1, kPal[ui::C_CYAN]);
        auto previousPen = SelectObject(cv.dc, pen);
        int y = yOf(cur);
        MoveToEx(cv.dc, area.left + 8, y, nullptr);
        LineTo(cv.dc, area.right - 58, y);
        SelectObject(cv.dc, previousPen);
        DeleteObject(pen);
        cv.textN(area.right - 150, y + 2, "现价 " + fmtPrice(cur), kPal[ui::C_CYAN], cv.fS);
    }
    const double latestChange = bars[bars.size() - 2].c > 0
        ? (cur / bars[bars.size() - 2].c - 1.0) * 100.0 : 0.0;
    char movement[32];
    std::snprintf(movement, sizeof(movement), "%+.2f%%", latestChange);
    cv.textN(area.left + 10, area.top + 29, "MA5", RGB(240,200,90), cv.fS);
    cv.textN(area.left + 57, area.top + 29, "MA10", RGB(220,120,230), cv.fS);
    cv.textN(area.left + 114, area.top + 29, "MA20", RGB(96,210,230), cv.fS);
    cv.textN(area.left + 10, area.top + 8,
             "浦江文旅（SHU） 近" + std::to_string(upCount + downCount) + "根 涨 " +
                 std::to_string(upCount) + " / 跌 " + std::to_string(downCount),
             kPal[C_TITLE], cv.fM);
    const std::string latest = "¥" + fmtPrice(cur) + "  " + movement;
    cv.textN(area.right - 12 - cv.textW(toW(latest), cv.fM), area.top + 8, latest,
             latestChange < 0 ? kPal[C_DOWN] : latestChange > 0 ? kPal[C_UP] : kPal[C_TEXT], cv.fM);
    // R17：十字光标 + OHLC 悬浮信息
    const POINT mp = g_mousePos;
    if (PtInRect(&kCrosshairArea, mp)) {
        int bi = (mp.x - area.left - 12) / bw;
        if (bi < 0) bi = 0;
        if (bi >= kMaxShow) bi = kMaxShow - 1;
        const StockBar& b = bars[start + static_cast<std::size_t>(bi)];
        const int cx = area.left + 12 + bi * bw + bw / 2;
        HPEN pen = CreatePen(PS_DOT, 1, RGB(150, 160, 180));
        auto op = SelectObject(cv.dc, pen);
        MoveToEx(cv.dc, cx, plotTop, nullptr);
        LineTo(cv.dc, cx, area.bottom - 12);
        MoveToEx(cv.dc, area.left + 8, mp.y, nullptr);
        LineTo(cv.dc, area.right - 58, mp.y);
        SelectObject(cv.dc, op);
        DeleteObject(pen);
        const double chg = b.o > 0 ? (b.c / b.o - 1.0) * 100.0 : 0.0;
        char tip[128];
        std::snprintf(tip, sizeof(tip),
                      "开%.2f 高%.2f 低%.2f 收%.2f (%+.1f%%) 量%.0f", b.o, b.h, b.l, b.c,
                      chg, b.v);
        const int tw = cv.textW(toW(tip), cv.fS) + 16;
        const int tx = std::clamp(static_cast<int>(mp.x + 10), static_cast<int>(area.left + 4),
                                   static_cast<int>(area.right) - tw - 4);
        RECT tipBox{tx, mp.y - 26, tx + tw, mp.y - 4};
        cv.fill(tipBox, RGB(12, 14, 20));
        HBRUSH frb = CreateSolidBrush(RGB(90, 100, 120));
        FrameRect(cv.dc, &tipBox, frb);
        DeleteObject(frb);
        cv.textN(tx + 8, mp.y - 22, tip,
                 chg >= 0 ? kPal[ui::C_UP] : kPal[ui::C_DOWN], cv.fS);
    }
}

static void drawStock(Canvas& cv) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    drawTopBar(cv);
    auto& market = *c->stock;
    const auto& balance = c->config.balance();
    const int cash = c->player->wallet().get();
    drawStockChart(cv);

    cv.panel(RECT{662,80,972,390});
    int y=90;
    auto row = [&](const std::string& label, const std::string& value, int color=C_TEXT) {
        cv.textN(676,y,label,kPal[C_DIM],cv.fS);
        cv.textN(770,y,value,kPal[color],cv.fS);
        y+=22;
    };
    row("我的持仓", std::to_string(market.shares())+" 股   ×"+std::to_string(market.leverage()),C_TITLE);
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
    const int amount = app.inputStr_.empty() && !app.inputActive_ ? 100 : std::atoi(app.inputStr_.c_str());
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

static void drawSaveload(Canvas& cv) {
    GuiApp& app = *g_app;
    if (app.ctx) drawTopBar(cv); // 标题页读档时没有对局，跳过 HUD
    cv.textN(28, 84, app.saveMode_ ? "保存进度" : "读取进度", kPal[ui::C_TITLE], cv.fL);
    int y = 130;
    for (const auto& s : app.saves.listSlots()) {
        std::string label = (s.slot == SaveManager::kAutoSlot ? "[自动档] " : "[槽位 " +
                             std::to_string(s.slot) + "] ") +
                            (s.exists ? s.summary : "（空）");
        cv.button(28, y, 880, 44, label, B_SL_SLOT, s.slot, true,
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
    const auto& achievements = c.config.achievements();
    const int got = c.unlockedAchievementCount();
    drawTopBar(cv);
    cv.textN(28, 84, "成就 · 已解锁 " + std::to_string(got) + "/" +
             std::to_string(achievements.size()), kPal[C_TITLE], cv.fL);
    const double ratio = achievements.empty() ? 0.0 : static_cast<double>(got) / achievements.size();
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
    int contentHeight = 0;
    for (const auto& a : achievements) {
        Card card{&a, c.flags->has("ach_" + a.id), 52, {}, {}};
        if (card.unlocked) {
            card.desc = cv.wrap(toW(a.desc), ui::kW - 112, cv.fM);
            card.hint = cv.wrap(toW("获取条件：" + a.hint), ui::kW - 112, cv.fS);
            card.height = 56 + static_cast<int>(card.desc.size()) * 22 +
                          static_cast<int>(card.hint.size()) * 18;
        }
        contentHeight += card.height + 8;
        cards.push_back(std::move(card));
    }
    drawScrollable(cv, RECT{28, 170, ui::kW - 28, 624}, contentHeight, [&](int y) {
        for (const auto& card : cards) {
            cv.panel(RECT{28, y, ui::kW - 28, y + card.height});
            if (card.unlocked) {
                cv.textN(44, y + 10, "✔ " + card.def->name, kPal[C_GOLD], cv.fL);
                int textY = y + 40;
                for (const auto& line : card.desc) {
                    cv.text(60, textY, line, kPal[C_TEXT], cv.fM);
                    textY += 22;
                }
                for (const auto& line : card.hint) {
                    cv.text(60, textY, line, kPal[C_DIM], cv.fS);
                    textY += 18;
                }
            } else {
                cv.textN(44, y + 14, "？ " + card.def->name, kPal[C_DIM], cv.fM);
            }
            y += card.height + 8;
        }
    });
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
        "· 22:00 后顶部时钟变红；体力 <20 闪烁警告；F1 帮助 / F2 消息日志 / M 静音 / +− 音量。",
        "· 学习有 10% 概率进入心流（额外 +2 分）；打工 15% 概率收到 ¥20-50 小费。",
        "· 社交疲劳：同一天对同一 NPC 第二次社交，好感收益减半；生日周好感双倍。",
        "· 室友好感 ≥60 → 每周两条情报；好感 ≥80 的 NPC 每周可能回赠专属礼物。",
        "· 市场每周通胀 5‰（期末约 +8.5%），单次买入满 5 件享 95 折。",
        "· 炒股：涨跌停 ±10%、成交量柱、MA5/10/20 均线、熔断冷静期、盘前跳空快讯、周分红。",
        "· 佣金 0.08% 双边收取，印花税 0.1% 仅卖出收取，两项各最低 ¥5。",
        "· 2 倍杠杆周息 3%，5 倍周息 8%。净值降至本金的 60% 或 35% 时分级提示。",
        "· 成就达标时自动解锁。可在图鉴查看获取条件，使用鼠标滚轮或翻阅按钮浏览。",
        "· 消息日志：校园右下按钮或 F2/L 键，含学期收入统计页脚。",
        "· 炒股页可选择现金仓位，试算 ±5% 的短线盈亏。按 9 输入本金，回车提交。",
    };
    drawScrollText(cv, RECT{40, 130, ui::kW - 40, 624},
                   wrapLines(cv, lines, ui::kW - 80, cv.fM), cv.fM, kPal[C_TEXT], 30);
    drawListFooter(cv);
}

static void drawEvent(Canvas& cv) {
    GuiApp& app = *g_app;
    const GameEvent* ev = app.evCur_;
    if (!ev) return;
    RECT dlg{120, 100, ui::kW - 120, ui::kH - 100};
    drawBackdrop(cv);
    cv.panel(dlg);
    cv.textN(dlg.left + 24, dlg.top + 18, "【" + ev->name + "】", kPal[ui::C_GOLD], cv.fL);
    constexpr int lineHeight = 24;
    const int bodyTop = dlg.top + 62;
    const int reserved = app.evResolved_ ? 60 : 54 * static_cast<int>(ev->choices.size());
    const int bottomLimit = dlg.bottom - 64 - reserved;
    const auto lines = cv.wrap(toW(app.evResolved_ ? app.evResult_ : ev->text),
                               dlg.right - dlg.left - 48, cv.fM);
    const int bodyBottom = std::min(bodyTop + static_cast<int>(lines.size()) * lineHeight, bottomLimit);
    drawScrollText(cv, RECT{dlg.left + 24, bodyTop, dlg.right - 24, bodyBottom},
                   lines, cv.fM, kPal[app.evResolved_ ? C_YELLOW : C_TEXT], lineHeight);
    drawScrollButtons(cv, dlg.right - 24, dlg.bottom - 52);
    int y = bodyBottom + 14;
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
    RECT dlg{150, 90, ui::kW - 150, ui::kH - 90};
    drawBackdrop(cv);
    cv.panel(dlg);
    cv.textN(dlg.left + 24, dlg.top + 16, "周日结算 · 第 " + std::to_string(app.rep_.week) + " 周结束",
             kPal[ui::C_TITLE], cv.fL);
    const int yCash = dlg.bottom - 108;
    drawScrollText(cv, RECT{dlg.left + 24, dlg.top + 58, dlg.right - 24, yCash - 10},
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
    RECT dlg{110, 70, ui::kW - 110, ui::kH - 70};
    drawBackdrop(cv);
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
    const int y = dlg.bottom - 192;
    drawScrollText(cv, RECT{dlg.left + 24, dlg.top + 70, dlg.right - 24, y - 12},
                   cv.wrap(toW(EndingJudge::narrate(*e, *c)), dlg.right - dlg.left - 48, cv.fM),
                   cv.fM, kPal[C_TEXT], 22);
    int portfolio = c->trade->estimatePortfolioValue(*c);
    std::string stat1 = "期末总资产：" + fmtMoney(c->player->wallet().get() + portfolio) +
                        "（目标 " + fmtMoney(c->config.balance().targetMoney) + "）";
    std::string stat2 = "平时分 " + std::to_string(c->player->studyScore()) +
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
    cv.textN(dlg.left + 24, y, stat1, kPal[ui::C_CYAN], cv.fM);
    cv.textN(dlg.left + 24, y + 24, stat2, kPal[ui::C_TEXT], cv.fM);
    cv.textN(dlg.left + 24, y + 48, stat3, kPal[ui::C_TEXT], cv.fM);
    cv.textN(dlg.left + 24, y + 72, stat4, kPal[ui::C_DIM], cv.fS);
    if (c->flags->has("bankrupt"))
        cv.textN(dlg.left + 24, y + 96,
                 "债务状况：欠债 ¥" + std::to_string(-c->player->wallet().get()) + " —— 征信已破产",
                 kPal[ui::C_RED], cv.fM);
    cv.button(dlg.left + 24, dlg.bottom - 64, 240, 46, "继续", B_END_NEXT);
    drawScrollButtons(cv, dlg.right - 24, dlg.bottom - 61);
}

// R13：确认弹窗（大额交易/删档/快进防误触）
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
    g_btns.clear();
    app.scrollLimit_ = app.scrollPage_ = 0;
    if (app.endingActive()) { drawEnding(cv); return; }
    if (app.repActive_) { drawReport(cv); return; }
    if (app.evCur_) { drawEvent(cv); return; }
    if (app.confirm_.active) { drawConfirm(cv); return; }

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
    app.sc = SC_CAMPUS;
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
    if (needsConfirm(code)) {
        app.confirm_ = {true, code, arg, confirmTextFor(code, arg)};
        audio::play("open");
        invalidate();
        return;
    }
    onButtonDirect(code, arg);
}

static void onButtonDirect(int code, int arg) {
    GuiApp& app = *g_app;
    GameContext* c = app.ctx.get();
    const Screen previousScreen = app.sc;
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
    case B_C_MUTE:    audio::setMuted(!audio::g_muted); g_app->saveGuiConfig(); break;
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
        } else app.popNextEvent();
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
    const POINT pt{px, py};
    const bool chartVisible = g_app && g_app->ctx && g_app->sc == SC_STOCK &&
                              !g_app->modalActive() && !g_app->confirm_.active &&
                              g_app->ctx->stock->bars().size() >= 2;
    const bool crosshairChanged = chartVisible &&
        (pt.x != g_mousePos.x || pt.y != g_mousePos.y) &&
        (PtInRect(&kCrosshairArea, pt) || PtInRect(&kCrosshairArea, g_mousePos));
    g_mousePos = pt;
    int code = B_NONE, arg = -1;
    for (const auto& b : g_btns) {
        if (b.code != B_NONE && PtInRect(&b.rc, pt)) {
            code = b.code;
            arg = b.arg;
            break;
        }
    }
    if (crosshairChanged || code != g_hoverCode || arg != g_hoverArg) {
        g_hoverCode = code;
        g_hoverArg = arg;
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
        audio::setMuted(!audio::g_muted);
        app.saveGuiConfig();
        invalidate();
        return;
    }
    if (vk == VK_F1 && app.ctx) { onButton(B_C_HELP, 0); return; } // R14：F1 帮助
    if (vk == VK_F2 && app.ctx) { onButton(B_C_LOG, 0); return; }  // R14：F2 日志
    if (vk == VK_OEM_PLUS || vk == VK_ADD) { // R5：音量 +
        audio::setVolume(audio::g_volume + 1);
        app.saveGuiConfig();
        invalidate();
        return;
    }
    if (vk == VK_OEM_MINUS || vk == VK_SUBTRACT) { // R5：音量 -
        audio::setVolume(audio::g_volume - 1);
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
    if (app.sc == SC_STOCK) { // 快捷键 1-8 与按钮一致（8 = K 线根数，9 = 金额输入）
        int idx = -1;
        if (vk >= '1' && vk <= '8') idx = static_cast<int>(vk - '1');
        const int codes[] = {B_ST_B1, B_ST_B10, B_ST_BALL, B_ST_SELL, B_ST_LEV, B_ST_LEARN, B_ST_CAFF, B_ST_BARS};
        if (idx >= 0) onButton(codes[idx], 0);
        else if (vk == '9' || vk == VK_NUMPAD9) onButton(B_ST_INPUT, 0);
        return;
    }
    if (app.sc == SC_CAMPUS) { // R4：校园数字/字母快捷键（与控制台版一致）
        switch (vk) {
        case '1': onButton(B_C_MOVE, 0); return;
        case '2': onButton(B_C_MARKET, 0); return;
        case '3': onButton(B_C_WORK, 0); return;
        case '4': onButton(B_C_STUDY, 0); return;
        case '5': onButton(B_C_SOCIAL, 0); return;
        case '6': onButton(B_C_SLEEP, 0); return;
        case '7': onButton(B_C_INV, 0); return;
        case '8': onButton(B_C_FINISH, 0); return;
        case '9': onButton(B_C_SAVE, 0); return;
        case '0': onButton(B_C_LOAD, 0); return;
        case 'X': onButton(B_C_STOCK, 0); return;
        case 'A': onButton(B_C_ACH, 0); return;
        case 'L': onButton(B_C_LOG, 0); return;
        case 'H': onButton(B_C_HELP, 0); return;
        case 'Q': onButton(B_C_TITLE, 0); return;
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

static POINT logicalFromClient(int px, int py) {
    if (!PtInRect(&g_viewport, POINT{px, py})) return POINT{-1, -1};
    return POINT{(px - g_viewport.left) * ui::kW / (g_viewport.right - g_viewport.left),
                 (py - g_viewport.top) * ui::kH / (g_viewport.bottom - g_viewport.top)};
}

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
               g_memDC, 0, 0, ui::kW, ui::kH, SRCCOPY);
}

static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        // WM_PAINT 会覆盖整个失效区域。
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        if (g_memDC && g_frameDirty) {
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
            g_frameDirty = false;
        }
        RECT client{};
        GetClientRect(hwnd, &client);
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
        onClick(p.x, p.y);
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
        if (g_app && !g_app->achievementCodeActive_)
            scrollContent(-GET_WHEEL_DELTA_WPARAM(wp) * 72 / WHEEL_DELTA);
        return 0;
    case WM_MOUSELEAVE:
        g_trackingMouse = false;
        updateHover(-1, -1);
        return 0;
    case WM_KEYDOWN:
        onKey(wp, (lp & (1L << 30)) != 0);
        return 0;
    case WM_TIMER:
        if (wp == 1 && g_app && g_app->ctx && !g_app->modalActive() &&
            !g_app->confirm_.active && g_app->ctx->player->energy().get() < 20) {
            invalidate();
        }
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 1);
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
        const auto walletBefore=ctx.player->wallet().get();
        const auto energyBeforeOrder=ctx.player->energy().get();
        const auto untouched=ctx.stock->toJson();
        sfCheck(!ctx.stock->buy(ctx,1).ok && !ctx.stock->buy(ctx,walletBefore+999).ok &&
                ctx.player->energy().get()==energyBeforeOrder && ctx.player->wallet().get()==walletBefore &&
                ctx.stock->toJson()==untouched && !ctx.flags->has("stock_traded"),
                "无效订单不扣体力、现金或解锁成就");
        const auto maxBudget=ctx.stock->maxBuyBudget(walletBefore);
        const auto maximum=ctx.stock->quoteBuy(maxBudget);
        sfCheck(maximum.shares>0 && maximum.cash<=walletBefore &&
                (maxBudget==walletBefore || ctx.stock->quoteBuy(maxBudget+1).cash>walletBefore),
                "最大买入自动预留佣金");
        const auto estimate=ctx.stock->quoteBuy(100);
        TradeResult sb = ctx.stock->buy(ctx, 100);
        sfCheck(sb.ok && walletBefore-ctx.player->wallet().get()==estimate.cash &&
                ctx.stock->shares()==estimate.shares, "买入实扣与试算一致");
        const auto saleEstimate=ctx.stock->quoteSale(ctx.stock->shares(),ctx.stock->price());
        sfCheck(sb.ok && ctx.stock->shares() > 0, "炒股买入建仓");
        TradeResult ss = ctx.stock->sellAll(ctx);
        sfCheck(ss.ok && ctx.stock->shares() == 0, "清仓平掉");
        sfCheck(ctx.player->wallet().get()==walletBefore-estimate.cash+saleEstimate.proceeds-estimate.loan,
                "清仓实收与试算一致");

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

        // 11. 成就：达标解锁，flag 防重复（股市买入已顺带解锁"初入股海"）
        auto newly = app.ctx->checkAchievements();
        app.ctx->player->wallet().add(20000); // 总资产超 8000
        newly = app.ctx->checkAchievements();
        sfCheck(!newly.empty(), "现金达标解锁成就");
        sfCheck(app.ctx->flags->has("ach_first_gold"), "成就 flag 写入");
        sfCheck(app.ctx->checkAchievements().empty(), "不重复解锁");
        app.saveGame(3, err); // 重存槽 3：带已解锁成就，供 GUI 成就页视觉验证

        // 12f. 股市 v1.2.3 新系统（成交量/账本/追保/盘前跳空/涨跌停）
        {
            // 成交量：每次 tick 出柱
            app.ctx->stock->onTick(*app.ctx);
            sfCheck(app.ctx->stock->bars().back().v > 0, "K 线带成交量（>0）");
            // 手续费：佣金最低 ¥5 计提（买 1000 元成本 → 佣金 max(5, 0.8) = 5）
            const long long feeBefore = app.ctx->stock->totalFees();
            const int rtBefore = app.ctx->stock->roundTrips();
            TradeResult tb = app.ctx->stock->buy(*app.ctx, 1000);
            sfCheck(tb.ok && app.ctx->stock->totalFees() >= feeBefore + 5, "买入佣金最低 ¥5 计提");
            TradeResult ts = app.ctx->stock->sellAll(*app.ctx);
            sfCheck(ts.ok && app.ctx->stock->roundTrips() == rtBefore + 1, "清仓 → 账本回合 +1");
            sfCheck(app.ctx->stock->totalFees() >= feeBefore + 10,
                    "卖出佣金 + 印花税计入累计手续费");
            sfCheck(app.ctx->stock->marginCallLevel() == 0, "空仓 → 无追保预警");
            // 盘前跳空：安全调用 + 价格仍为正
            app.ctx->stock->onNewDay(*app.ctx);
            sfCheck(app.ctx->stock->price() > 0.4 && app.ctx->stock->price() < 999.0,
                    "盘前跳空后价格在合法区间");
            // 涨跌停：全部 K 线收盘涨跌幅 ≤ ±10%
            bool limitOk = true;
            const auto& bars = app.ctx->stock->bars();
            for (std::size_t i = 1; i < bars.size(); ++i)
                if (bars[i].o > 0 && std::fabs(bars[i].c / bars[i].o - 1.0) > 0.101)
                    limitOk = false;
            sfCheck(limitOk, "全部 K 线收盘涨跌幅 ≤ ±10%（涨跌停板）");
        }

        // 12g. 整体版新机制（大宗折扣/通胀/情报翻倍/生日周/社交疲劳/坏档守门）
        {
            auto drain = [&app]() { // 随机事件弹窗排空（避免阻塞后续 performAction）
                while (app.evCur_) app.closeEvent();
            };
            // R2 通胀：week1 → week18 同参数比价（期间不重摇噪声/趋势）
            app.ctx->market->syncWeek(1);
            const int p1 = app.ctx->market->buyPrice("store", "coffee_ticket");
            app.ctx->market->syncWeek(18);
            const int p18 = app.ctx->market->buyPrice("store", "coffee_ticket");
            sfCheck(p18 > p1, "通货膨胀：期末物价高于期初");
            app.ctx->market->syncWeek(app.ctx->time->week());
            // R3 好友密报：追加后情报 2 条
            app.ctx->market->rollRumor();
            app.ctx->market->rollExtraRumor();
            sfCheck(app.ctx->market->rumorTexts().size() == 2, "好友密报 → 情报两条");
            // R6 生日周：确定性 + 区间合法
            sfCheck(NpcSystem::birthWeek("roommate") == NpcSystem::birthWeek("roommate") &&
                        NpcSystem::birthWeek("roommate") >= 1 &&
                        NpcSystem::birthWeek("roommate") <= 16,
                    "NPC 生日周确定性散列（1..16）");
            // R1 大宗折扣：去超市买入 10+ 件享受 95 折
            app.performAction(std::make_unique<MoveCommand>("store"));
            drain();
            bool bulkTested = false;
            for (const auto& li : app.ctx->market->listAt(app.ctx->locationId)) {
                if (!li.canBuy || li.quotaLeft < 5 || li.buyPrice < 3) continue;
                if (app.ctx->player->wallet().get() < li.buyPrice * 5) continue;
                TradeResult rb = app.ctx->trade->buy(*app.ctx, li.goods->id, 5);
                if (!rb.ok) {
                    std::cout << "  [dbg] 大宗尝试 " << li.goods->id << " 失败: " << rb.msg << "\n";
                    continue;
                }
                bulkTested = rb.msg.find("大宗折扣") != std::string::npos;
                if (!bulkTested)
                    std::cout << "  [dbg] 大宗尝试 " << li.goods->id << " 成功但无折扣标记: " << rb.msg << "\n";
                break;
            }
            sfCheck(bulkTested, "单次买入 ≥5 件触发大宗折扣 95 折");
            // R5 社交疲劳：回宿舍对室友连聊两次，第二次收益不高于第一次
            app.performAction(std::make_unique<MoveCommand>("dorm"));
            drain();
            const int aff0 = app.ctx->npcs->affinity("roommate");
            const SocialPickCommand s1("roommate", "闲聊一", 5);
            s1.execute(*app.ctx);
            const int aff1 = app.ctx->npcs->affinity("roommate");
            const SocialPickCommand s2("roommate", "闲聊二", 5);
            s2.execute(*app.ctx);
            const int aff2 = app.ctx->npcs->affinity("roommate");
            sfCheck((aff1 - aff0) >= (aff2 - aff1), "社交疲劳：同一天第二次收益不增");
            // R17 坏档守门：读失败/空槽不影响当前对局
            const int moneyNow = app.ctx->player->wallet().get();
            std::string err2;
            if (app.saves.load(5, &err2).is_null()) sfCheck(!app.loadGame(5, err2), "空槽读档安全失败");
            else app.saves.remove(5, &err2);
            sfCheck(app.ctx->player->wallet().get() == moneyNow, "读档失败不影响当前对局");
        }

        // 12b. 消息日志（R3）+ BGM 跟随地点（不同地点不同主题）
        const size_t logBefore = app.msgLog_.size();
        app.performAction(std::make_unique<StudyCommand>());
        sfCheck(app.msgLog_.size() > logBefore, "行动写入消息日志");
        sfCheck(app.msgLog_.size() <= 30, "消息日志上限 30 条");
        sfCheck(audio::g_currentTrack == "campus", "宿舍 → 校园默认主题");
        app.performAction(std::make_unique<MoveCommand>("library"));
        while (app.evCur_) app.closeEvent(); // 随机事件排空（不阻塞后续行动）
        sfCheck(audio::g_currentTrack == "library", "移动到图书馆 → BGM 换图书馆主题");
        app.performAction(std::make_unique<MoveCommand>("dorm"));
        while (app.evCur_) app.closeEvent();
        sfCheck(audio::g_currentTrack == "campus", "回宿舍 → BGM 换回校园主题");

        // 12c. GUI 配置持久化（R6）
        audio::g_muted = true;
        audio::setVolume(3);
        app.saveGuiConfig();
        audio::setMuted(false);
        audio::setVolume(0);
        app.loadGuiConfig();
        sfCheck(audio::g_muted && audio::g_volume == 3, "静音/音量配置往返一致");
        audio::setMuted(false);
        audio::setVolume(2);
        app.saveGuiConfig(); // 恢复默认，避免污染后续运行

        // 12d. 音轨系统（地点→音轨映射 + 切换只记录名，无音频时安全）
        sfCheck(std::string(audio::trackForLocation("library")) == "library",
                "图书馆 → library 主题");
        sfCheck(std::string(audio::trackForLocation("dorm")) == "campus" &&
                    std::string(audio::trackForLocation("nowhere")) == "campus",
                "宿舍/未知地点 → 校园默认主题");
        audio::switchTrack("stock");
        sfCheck(audio::g_currentTrack == "stock", "音轨名切换成功（无音频初始化也安全）");
        audio::switchTrack("campus");

        // 12e. 存档删除（R7）
        sfCheck(app.saveGame(4, err), "保存槽 4 供删除测试");
        sfCheck(app.saves.remove(4, &err), "删除槽 4");
        sfCheck(app.saves.load(4, &err).is_null(), "删除后读档返回空");
        sfCheck(app.saves.remove(4, &err), "重复删除（不存在视为成功）");

        // 12. 成就数据带 hint（GUI 展示获取条件用）
        bool hasHint = true;
        for (const auto& a : app.cfg.achievements())
            if (a.hint.empty()) hasHint = false;
        sfCheck(hasHint, "全部成就带 hint 获取条件文本");

        // 杠杆买入、跨周利息与强平账本采用同一个净现金口径。
        {
            Random testRng(193);
            EventBus testBus;
            GameContext financed(app.cfg, testRng, testBus);
            financed.initNewGame();
            financed.stock->setLeverage(5);
            const int before = financed.player->wallet().get();
            const auto q = financed.stock->quoteBuy(600);
            const auto order = financed.stock->buy(financed, 600);
            sfCheck(order.ok && q.loan > 0 && q.loan == financed.stock->loan() &&
                    before - financed.player->wallet().get() == q.cash,
                    "杠杆买入与试算一致");
            const auto expectedInterest = financed.stock->weeklyInterest(q.loan);
            const auto interest = financed.stock->chargeWeeklyInterest();
            sfCheck(expectedInterest > 0 && interest == expectedInterest &&
                    financed.stock->loan() == q.loan + interest, "融资周息与试算一致");
            financed.stock->applyExternalShock(financed, 0.6);
            const auto pnl = financed.player->wallet().get() - before;
            sfCheck(financed.stock->shares() == 0 && financed.stock->loan() == 0 &&
                    pnl < -q.cash && financed.stock->realizedTotal() == pnl &&
                    financed.player->incomeStock() == pnl, "爆仓亏损包含融资缺口");
        }

        // 13. 结局判定 + 重新开局
        app.ctx->flags->set("bankrupt");
        app.checkBankruptcy();
        sfCheck(app.endingActive(), "破产 flag → 结局激活");
        sfCheck(app.ending_ != nullptr && app.endingPage_ == 0, "结局页 0（结局文本）");
        onButton(B_END_NEXT, 0);
        sfCheck(app.endingPage_ == 1, "结局页 1（重新开局）");
        onButton(B_END_RESTART, 0);
        sfCheck(!app.endingActive() && app.ctx && app.ctx->time->week() == 1, "重新开局回到第 1 周");
        // 新局复现答辩的键盘交易，并验证长按不会重复提交或代替确认。
        onKey('1', false);
        onKey(VK_RETURN, false);
        onKey('X', false);
        auto& trading = *app.ctx;
        const int cash = trading.player->wallet().get();
        const int energy = trading.player->energy().get();
        onKey('9', false);
        sfCheck(app.inputActive_ && app.inputStr_.empty(), "金额快捷键进入空白输入");
        onKey(VK_NUMPAD1, false);
        onButton(B_ST_B1, 0);
        onButton(B_ST_BALL, 0);
        sfCheck(!app.confirm_.active && trading.player->wallet().get() == cash &&
                trading.stock->shares() == 0 && app.inputStr_ == "1",
                "编辑自定义金额时忽略快捷交易，保留金额草稿");
        onKey(VK_RETURN, false);
        sfCheck(app.inputActive_ && app.inputStr_ == "1" &&
                app.stFeedback_.find("买入失败") != std::string::npos &&
                trading.player->wallet().get() == cash &&
                trading.player->energy().get() == energy && trading.stock->shares() == 0,
                "一元拒单保留草稿、现金、体力和持仓");
        onKey(VK_ESCAPE, false);
        onKey(VK_ESCAPE, true);
        sfCheck(!app.inputActive_ && app.sc == SC_STOCK, "长按 Esc 不会从金额框退到校园");
        const auto quote = trading.stock->quoteBuy(100);
        onKey('1', false);
        onKey('1', true);
        sfCheck(trading.stock->shares() == quote.shares &&
                cash - trading.player->wallet().get() == quote.cash,
                "长按快捷买入只成交一次");
        onKey('4', false);
        onKey(VK_RETURN, true);
        sfCheck(app.confirm_.active && trading.stock->shares() == quote.shares,
                "自动重复的回车不会确认清仓");
        onKey(VK_RETURN, false);
        sfCheck(!app.confirm_.active && trading.stock->shares() == 0, "重新按回车后清仓");
        onKey(VK_ESCAPE, false);
        onKey('X', false);
        sfCheck(app.stFeedback_ == GuiApp::kStockIntro && !app.msgLog_.empty(),
                "重新进入股市时恢复操作提示，保留消息日志");
        onKey(VK_ESCAPE, false);
        onKey('A', false);
        const auto savedBeforeCode = app.ctx->toJson();
        onKey(VK_F8, false);
        onKey('X', false);
        onKey(VK_RETURN, false);
        sfCheck(app.achievementCodeActive_ && app.ctx->toJson() == savedBeforeCode,
                "暗码输入拒绝无效值并保留当前对局");
        for (const char key : std::string("SHUALL")) onKey(key, false);
        onKey(VK_RETURN, false);
        sfCheck(!app.achievementCodeActive_ &&
                app.ctx->unlockedAchievementCount() == static_cast<int>(app.cfg.achievements().size()),
                "通过成就页暗码解锁全部成就");
        onButton(B_END_TITLE, 0);
        app.backToTitle();
        sfCheck(app.sc == SC_TITLE && !app.ctx, "回标题清空对局");

        // 14. 周报、自动档与剧情弹窗衔接，用正式按钮和键盘入口验证。
        app.newGame();
        onKey('1', false);
        onKey(VK_RETURN, false);
        app.ctx->time->fromJson(Json{{"week",10}});
        app.finishWeekNow();
        sfCheck(app.repActive_ && !app.evCur_, "周报优先于第 11 周事件");
        onButton(B_REP_OK, 0);
        sfCheck(app.evCur_ && app.evCur_->id == "w11_chrysanthemum", "关闭周报出现菊文化节");
        app.backToTitle();
        std::string reloadErr;
        sfCheck(app.loadGame(SaveManager::kAutoSlot, reloadErr) && app.evCur_ &&
                app.evCur_->id == "w11_chrysanthemum", "自动档恢复待选择的菊文化节");
        onKey('1', false);
        onKey(VK_RETURN, false);
        sfCheck(app.ctx->flags->has("festival_shift"), "守摊选择写入后续补贴条件");
        app.ctx->time->fromJson(Json{{"week",18},{"day",5},{"hour",8}});
        app.ctx->player->addStudy(40);
        app.ctx->npcs->addAffinity("roommate", 90);
        for (auto flag : {"bro_talk","evt_done_bro_talk","bro_partner","evt_done_bro_plan",
                          "relay_cards","relay_notes"}) app.ctx->flags->set(flag);
        onButton(B_C_SLEEP, 0);
        sfCheck(app.evCur_ && app.evCur_->id == "bro_box", "周六睡觉后收到旧书箱邀约");
        onKey('1', false);
        onKey(VK_RETURN, false);
        onButton(B_C_SLEEP, 0);
        sfCheck(app.repActive_ && app.endAfterRep_, "最后一个周日睡觉仍正常结算");
        onButton(B_REP_OK, 0);
        sfCheck(app.ending_ && app.ending_->id == "relay", "周报后进入旧书接力结局");
        app.backToTitle();
        sfCheck(app.loadGame(SaveManager::kAutoSlot, reloadErr) && app.ending_ &&
                app.ending_->id == "relay", "期末自动档恢复结局");
        app.backToTitle();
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
        ReleaseDC(g_hwnd, winDc);
        createFonts();

        scenes.load(fs::path(dataDir) / "scenes", ui::kW, ui::kH);
        app.loadGuiConfig();
        audio::init(fs::path(dataDir) / "music");

        ShowWindow(g_hwnd, nShow);
        UpdateWindow(g_hwnd);
        invalidate();
        SetTimer(g_hwnd, 1, 500, nullptr); // R13：500ms 心跳（低体力闪烁等动画驱动）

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
        return 0;
    } catch (const std::exception& e) {
        MessageBoxW(nullptr, toW(std::string("[启动失败] ") + e.what()).c_str(),
                    L"校园浮生录", MB_ICONERROR);
        return 1;
    }
}