// 功能导读  读取 endings.json 的优先级和条件。先排顺序再逐项检查，找到第一项满足的结局就停止。
// 跨文件追踪  F16。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/events/EndingJudge.h
//
// D08  昀  区分多项成就与单一结局
// 成就逐项检查，可以同时获得多个。结局按优先级逐项测试，第一项满足全部条件就停止。
// 自测  同时满足校园合伙人和学业结局时，核对前者优先。
#include "events/EndingJudge.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>

#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "events/Condition.h"

const EndingDef* EndingJudge::judge(const GameContext& ctx) {
    // 按 priority 排序判定（不修改 cfg 中的顺序）
    std::vector<const EndingDef*> sorted;
    for (const auto& e : ctx.config.endings()) sorted.push_back(&e);
    // F16.08  只排序指针副本，保留配置表原顺序。优先级数字小的先检查。
    std::sort(sorted.begin(), sorted.end(),
              // 按优先级数字从小到大排好，数字更小的先试。
              [](const EndingDef* a, const EndingDef* b) { return a->priority < b->priority; });

    for (const auto* e : sorted) {
        bool all = true;
        for (const auto& cj : e->conditions) {
            auto cond = ConditionFactory::create(cj);
            bool ok = cond->test(ctx);
#ifdef ENDING_DEBUG
            std::cout << "  [debug] ending=" << e->id << " type=" << cj.value("type", "?")
                      << " ok=" << ok << "\n";
#endif
            if (!ok) {
                all = false;
                break;
            }
        }
        // 遇到第一个所有条件都满足的结局，就交回并停止。
        // F16.09  命中第一条全部满足的记录就返回。所有记录都不匹配时抛出异常，提醒检查兜底结局。
        if (all) return e;
    }
    throw std::runtime_error("endings.json 缺少兜底结局（priority=99, always）");
}
