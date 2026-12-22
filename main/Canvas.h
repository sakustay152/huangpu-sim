// 功能导读  按钮既要画在屏幕上，也要登记命中矩形和参数供鼠标检查。文字测量和绘制要使用匹配的字体。
// 跨文件追踪  F21。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
//
#pragma once
// 窗口基础工具。页面只调用 button、fit 和 wrap，不需要自己管理绘图设备。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <vector>
#include <cstdio>

static std::wstring toW(const std::string& s) {
    // 如果输入文字是空的，就交回空文字。
    if (s.empty()) return std::wstring();
    const int bytes = static_cast<int>(s.size());
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), bytes, nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), bytes, w.data(), n);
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
// 渲染画布 + 按钮
// ============================================================
namespace ui {

constexpr int kW = 1000;
constexpr int kH = 700;

// 附录  画布  把按钮图案和点击范围分开
// 画布统一处理文字、矩形、颜色与尺寸。绘制按钮时登记命中区域，按下时的位移只改变图案。
// 自测  按住按钮边缘，在原处松开，检查是否仍能触发。
enum Color : int {
    C_BG, C_PANEL, C_BORDER, C_TEXT, C_DIM, C_CYAN, C_GOLD, C_GREEN, C_RED,
    C_MAGENTA, C_YELLOW, C_BTN, C_BTN_HOVER, C_BTN_TEXT, C_UP, C_DOWN,
    C_TITLE, C_WHITE,
};

// 夜蓝底色、暖金重点色和青色交互反馈。涨跌保持红绿约定。
static const COLORREF kPal[] = {
    RGB(10,23,39),    RGB(16,35,54),   RGB(56,83,104),  RGB(238,239,230),
    RGB(170,193,205), RGB(124,220,218),RGB(255,187,91), RGB(123,228,183),
    RGB(255,148,121), RGB(243,181,206),RGB(255,216,147),RGB(26,51,73),
    RGB(37,79,99),    RGB(237,243,241),RGB(255,113,103),RGB(76,213,159),
    RGB(255,222,160), RGB(255,251,236),
};

// 按钮编号（点击分发用）
enum BtnCode {
    B_NONE = 0,
    B_TITLE_NEW, B_TITLE_LOAD, B_TITLE_HELP, B_TITLE_EXIT,
    B_C_MOVE, B_C_MARKET, B_C_WORK, B_C_STUDY, B_C_SOCIAL, B_C_SLEEP,
    B_C_INV, B_C_FINISH, B_C_SAVE, B_C_LOAD, B_C_STOCK, B_C_ACH,
    B_C_HELP, B_C_TITLE, B_C_MUTE, B_C_LOG,
    B_TRAVEL_LOC, // arg=地点下标
    B_MK_BUY1, B_MK_BUY_MAX, B_MK_SELL1, B_MK_SELL_ALL, // arg=商品行
    B_BACK, B_SCROLL,
    B_ACH_CODE, B_ACH_REDEEM, B_ACH_CANCEL,
    B_SO_OPT, // arg 与屏幕一致，1～3 聊天，4 送礼。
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
    int pressCode = B_NONE, pressArg = -1;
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
        // 先选好颜色，准备一支用来填充的画刷。
        HBRUSH b = CreateSolidBrush(c);
        // 用它填满一个长方形。
        FillRect(dc, &rc, b);
        // 用完这支画刷，释放它占用的资源。
        DeleteObject(b);
    }
    void outline(RECT rc, COLORREF color) const {
        HBRUSH b = CreateSolidBrush(color);
        // 这里另有一个功能，只画外面的边框。
        FrameRect(dc, &rc, b);
        DeleteObject(b);
    }
    void panel(RECT rc) const {
        // 画面板先填里面的颜色。
        fill(rc, kPal[C_PANEL]);
        // 最后加边框。
        outline(rc, kPal[C_BORDER]);
        fill({rc.left, rc.top, rc.left + 29, rc.top + 2}, kPal[C_GOLD]);
    }
    // 按可用空间选择字号。异常长的存档和事件文本也不会盖住相邻控件。
    void fit(RECT r, const std::wstring& str, COLORREF color, HFONT font, UINT align=DT_LEFT) const {
        if (textW(str,font) > r.right-r.left) font = fS;
        SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        DrawTextW(dc, str.c_str(), static_cast<int>(str.size()), &r,
                  align | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    void bar(int x, int y, int w, int h, double ratio, COLORREF c) const {
        RECT bg{x, y, x + w, y + h};
        fill(bg, kPal[C_BORDER]);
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
        // F21.01  画按钮时保存矩形、功能编号和参数。两行相同的购买按钮靠参数区分具体商品。
        b.rc = {x, y, x + w, y + h};
        b.label = toW(label);
        b.code = enabled ? code : B_NONE;
        b.arg = arg;
        b.enabled = enabled;
        b.tone = tone;
        const bool hov = b.code != B_NONE && b.code == hoverCode && b.arg == hoverArg;
        // F21.04  只有当前悬停目标和按下目标相同才画按压效果。改变颜色和文字位置不会执行游戏规则。
        const bool pressed = hov && code == pressCode && arg == pressArg;
        const bool primary = code==B_TITLE_NEW || code==B_EV_OK || code==B_REP_OK ||
                             code==B_END_NEXT || code==B_END_RESTART || code==B_CONFIRM_OK;
        const COLORREF bg = !enabled ? RGB(19,38,53) :
            primary ? (hov ? kPal[C_TITLE] : kPal[C_GOLD]) :
            hov ? kPal[C_BTN_HOVER] : kPal[tone];
        const COLORREF ink = !enabled ? RGB(133,155,167) :
            primary ? kPal[C_BG] : hov ? kPal[C_TITLE] : kPal[C_BTN_TEXT];
        // 按下时只移动按钮的图案。命中矩形 b.rc 留在原地，松手时仍能判断是否取消。
        if (pressed) {
            fill(b.rc, RGB(11,28,40));
            fill({x+2,y+3,x+w-2,y+h-1},primary ? RGB(238,163,55) : RGB(12,98,108));
            y += 2;
        } else fill(b.rc,bg);
        outline(b.rc, !enabled ? RGB(39,58,74) : hov ? kPal[C_GOLD] :
                primary ? kPal[C_TITLE] : kPal[C_BORDER]);
        if (enabled && h >= 34)
            fill({x+2,y+1,x+w-2,y+2},primary ? RGB(255,224,157) : hov ? kPal[C_GOLD] : RGB(50,78,98));
        if (sub.empty()) {
            if (!b.label.empty())
                fit({x+5,y,x+w-5,y+h}, b.label, ink, code==B_TITLE_NEW ? fL : fM, DT_CENTER);
        } else {
            fit({x+4,y+2,x+w-4,y+h-21}, b.label, ink, fM, DT_CENTER);
            fit({x+4,y+h-23,x+w-4,y+h-2}, toW(sub), kPal[C_DIM], fS, DT_CENTER);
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
                    // 中文避头尾。若新行将以逗号开始，连同前一个字一起换行。
                    static const std::wstring closing = L"，。！？、；：）】》」’”％…";
                    static const std::wstring opening = L"（【《「‘“￥¥";
                    size_t split = cur.size();
                    while (split > 1 && (closing.find(probe[split]) != std::wstring::npos ||
                                         opening.find(probe[split-1]) != std::wstring::npos) &&
                           textW(probe.substr(split-1), f) <= maxW)
                        --split;
                    out.push_back(probe.substr(0,split));
                    cur = probe.substr(split);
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
