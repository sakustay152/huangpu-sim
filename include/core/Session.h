// 功能导读  重点看命令的返回值如何决定后续处理。再看 applyChoice 何时记录已回答，何时把具体奖励交给效果对象。
// 配套文件  src/core/Session.cpp
//
// A07  林  区分操作成功和时间前进
// 先执行一次命令。失败或不耗时就提前返回，成功且耗时才处理时间和后续事件。作答另有防重检查。
// 自测  对比喝咖啡、买书和余额不足三种情况，逐一核对时钟。
#pragma once
// ============================================================
// [core/Session] 行动管道（组长 A 维护）
// Win32 主窗口与 headless 模拟器共用的"一次行动"逻辑：
//   检查时间 → 执行命令 → 耗时才更新股价 → 跨天时刷新行情 → 优先人物支线，再尝试随机事件
// 事件如何被"选择"由调用方决定：交互版弹对话框让玩家选，
// 模拟器由 Bot 策略选 —— 同一套规则，两种前端。
// ============================================================
#include <string>

#include "core/ICommand.h"

class GameContext;
class GameEvent;

struct ActionOutcome {
    // result 存放刚才那一组答案，供后面的程序查看。
    ActionResult result;
    const GameEvent* event = nullptr; // 本行动触发的人物或随机事件（可能为空）
    bool fainted = false;             // 熬过凌晨 2 点 → 昏迷送校医院
    bool weekAdvanced = false;        // 本行动跨越了周日 → 需要周结算
};

class Session {
public:
    // 执行一次行动（人物支线优先于随机事件；事件由调用方解决）
    static ActionOutcome runAction(GameContext& ctx, const ICommand& cmd);

    // 应用事件的某个选项，返回反馈文本；同时登记冷却/一次性标记
    static std::string applyChoice(GameContext& ctx, const GameEvent& ev, int choiceIdx);
};
