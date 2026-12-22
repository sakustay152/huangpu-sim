// 功能导读  历史记录按时间横向排列，数值换算成纵坐标。观察如何防止数据太少或上下界相等时计算出错。
// 跨文件追踪  F19。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
//
#pragma once
// 画图时只读取传入的行情和显示范围。不访问当前对局，也不能发出交易。
#include "Canvas.h"
#include "stock/StockSystem.h"
#include <algorithm>
#include <cmath>

namespace ui {
inline void drawStockChart(Canvas& cv, RECT area, const StockSystem& stock, int kShow,
                           const RECT& plot, POINT mp) {
    // 拿到已有的图表记录列表。
    const auto& bars = stock.bars();
    cv.panel(area);
    // 数一数记录。若少于两条，就先走提示分支。
    // F19.06  历史不足两条时只画等待提示，直接返回，避免后面的绘制逻辑使用不存在的数据。
    if (bars.size() < 2) {
        cv.textN(area.left+22,area.top+25,"浦江文旅（SHU）    开盘价 ¥" + fmtPrice(stock.price()),kPal[C_TITLE],cv.fL);
        // 在画面上写“等待第一根 K 线”。K 线是图里的一条数值记录。
        cv.textN(area.left+22,area.top+92,"等待第一根 K 线",kPal[C_TEXT],cv.fM);
        cv.textN(area.left+22,area.top+124,"进货、移动和学习会推进行情。股票成交消耗体力。",kPal[C_DIM],cv.fM);
        cv.textN(area.left+22,area.top+161,"先选一档本金，在右下角看预计股数、扣款和费用。",kPal[C_CYAN],cv.fS);
        // 显示完提示后结束这次画图。
        return;
    }
    // 记录足够时，最多只显示已有的那些记录。
    const int kMaxShow = std::min(kShow, static_cast<int>(bars.size()));
    std::size_t start = bars.size() > static_cast<std::size_t>(kMaxShow)
                            ? bars.size() - static_cast<std::size_t>(kMaxShow)
                            : 0;
    double lo = bars[start].l, hi = bars[start].h;
    for (std::size_t i = start; i < bars.size(); ++i) {
        lo = std::min(lo, bars[i].l);
        hi = std::max(hi, bars[i].h);
    }
    const double avg = stock.shares() > 0 ? stock.avgCost() : 0.0;
    const double cur = stock.price();
    if (avg > 0) { lo = std::min(lo, avg); hi = std::max(hi, avg); }
    // F19.07  若所有值相同，先给纵轴留出非零跨度，随后除以高度差时才不会除零。
    if (hi - lo < 1e-9) hi = lo + 1.0;
    const double pad = (hi - lo) * 0.14;
    lo -= pad;
    hi += pad;
    // R2：底部预留成交量区（无成交量数据的旧档自动隐藏）
    double maxV = 0;
    for (std::size_t i = start; i < bars.size(); ++i) maxV = std::max(maxV, bars[i].v);
    const bool hasVol = maxV > 0;
    const int volH = hasVol ? 56 : 0;
    const int volTop = area.bottom - 10 - volH;
    const int plotTop = plot.top;
    const int chartH = volTop - plotTop - 6;
    // F19.08  屏幕坐标向下增大。用最高值减去当前值，就能把较大的数放在图表较上方。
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
    // 柱宽与横坐标间隔分开计算，开局只有两根 K 线也能看清上下影线。
    const int bw = (area.right - area.left - 70) / kMaxShow;
    const int halfBody = std::clamp(bw / 3, 1, 14);
    int upCount = 0, downCount = 0, flatCount = 0;
    std::size_t idx = 0;
    for (std::size_t i = start; i < bars.size(); ++i, ++idx) {
        const StockBar& b = bars[i];
        if (b.c > b.o) ++upCount;
        else if (b.c < b.o) ++downCount;
        else ++flatCount;
        const COLORREF col = kPal[b.c > b.o ? ui::C_UP : b.c < b.o ? ui::C_DOWN : ui::C_DIM];
        const int x = area.left + 12 + static_cast<int>(idx) * bw + bw / 2;
        HPEN pen = CreatePen(PS_SOLID, 1, col);
        HBRUSH br = CreateSolidBrush(col);
        auto oldPen = SelectObject(cv.dc, pen);
        MoveToEx(cv.dc, x, yOf(b.h), nullptr);
        LineTo(cv.dc, x, yOf(b.l));
        int yTop = yOf(std::max(b.o, b.c));
        int yBot = yOf(std::min(b.o, b.c));
        if (yBot - yTop < 1) yBot = yTop + 1;
        RECT body{x - halfBody, yTop, x + halfBody + 1, yBot};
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
            const int x = area.left + 12 + static_cast<int>(i - start) * bw + bw / 2;
            const int vh = static_cast<int>(b.v / maxV * (volH - 14));
            RECT vb{x - halfBody, area.bottom - 10 - vh, x + halfBody + 1, area.bottom - 10};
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
        const auto tag=toW("现价 " + fmtPrice(cur));
        const int right=area.right-60;
        const int left=right-cv.textW(tag,cv.fS)-12;
        cv.fill({left,y-10,right,y+10},kPal[C_CYAN]);
        cv.fit({left,y-10,right,y+10},tag,kPal[C_BG],cv.fS,DT_CENTER);
    }
    const double latestChange = bars[bars.size() - 2].c > 0
        ? (cur / bars[bars.size() - 2].c - 1.0) * 100.0 : 0.0;
    char movement[32];
    std::snprintf(movement, sizeof(movement), "%+.2f%%", latestChange);
    cv.textN(area.left + 10, area.top + 29, "MA5", RGB(240,200,90), cv.fS);
    cv.textN(area.left + 57, area.top + 29, "MA10", RGB(220,120,230), cv.fS);
    cv.textN(area.left + 114, area.top + 29, "MA20", RGB(96,210,230), cv.fS);
    cv.textN(area.left + 10, area.top + 8,
             "浦江文旅（SHU） 近" + std::to_string(kMaxShow) + "根 涨 " +
                 std::to_string(upCount) + " / 跌 " + std::to_string(downCount) + " / 平 " + std::to_string(flatCount),
             kPal[C_TITLE], cv.fM);
    const std::string latest = "¥" + fmtPrice(cur) + "  " + movement;
    cv.textN(area.right - 12 - cv.textW(toW(latest), cv.fM), area.top + 8, latest,
             latestChange < 0 ? kPal[C_DOWN] : latestChange > 0 ? kPal[C_UP] : kPal[C_TEXT], cv.fM);
    // R17：十字光标 + OHLC 悬浮信息
    if (PtInRect(&plot, mp)) {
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


} // namespace ui
