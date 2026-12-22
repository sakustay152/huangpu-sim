// 功能导读  读取 endings.json 的优先级和条件。先排顺序再逐项检查，找到第一项满足的结局就停止。
// 配套文件  src/events/EndingJudge.cpp
//
// D08  昀  区分多项成就与单一结局
// 成就逐项检查，可以同时获得多个。结局按优先级逐项测试，第一项满足全部条件就停止。
// 自测  同时满足校园合伙人和学业结局时，核对前者优先。
#pragma once
// ============================================================
// [events/EndingJudge] 结局判定（D 主责；A 集成最小版）
// endings.json 按 priority 从小到大，第一个条件全通过的结局生效；
// 复用事件的条件工厂 —— 一套机制两处复用。
// ============================================================
#include "core/ConfigDefs.h"

class GameContext;

class EndingJudge {
public:
    // 永远返回非空（endings.json 里必须有 priority=99 的默认结局兜底）
    // judge 的工作是选出一个结局。
    static const EndingDef* judge(const GameContext& ctx);
};
