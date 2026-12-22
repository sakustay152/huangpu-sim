// 功能导读  条件回答能否继续。事件和结局都能通过 test 检查同一类要求，组合条件时遇到第一个失败就可以停止。
//
// D01  昀  区分事件、条件和效果
// 事件保存可选回答，条件负责判断能否发生，效果负责实际改动。固定、随机和人物事件共用基础检查。
// 自测  给已答过的一次性故事再做检查，确认不会重播。
#pragma once
// ============================================================
// [core/ICondition] 条件接口（组长 A 维护，W1 冻结接口；D 实现）
// 同一套条件既用于"事件能否触发"，也用于"结局判定"（EndingJudge），
// 数据全部来自 JSON —— 一套机制两处复用。
// ============================================================
#include <string>

class GameContext;

class ICondition {
public:
    virtual ~ICondition() = default;

    // 一项条件用 test 检查，答案是“是”或“否”。
    virtual bool test(const GameContext& ctx) const = 0;
};
