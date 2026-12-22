// 功能导读  用 GiftCommand 对照抽象接口。Session 持有接口引用，只管执行和看结果，具体的礼物扣除写在 Commands.cpp。
//
// A07  林  区分操作成功和时间前进
// 先执行一次命令。失败或不耗时就提前返回，成功且耗时才处理时间和后续事件。作答另有防重检查。
// 自测  对比喝咖啡、买书和余额不足三种情况，逐一核对时钟。
#pragma once
// ============================================================
// [core/ICommand] 玩家行动命令接口（组长 A 维护）
// 分工 7.2：Command 模式 —— 移动/打工/学习/社交/休息都是命令对象，
// 执行后把结果交给调用者。读取结果不会再次执行命令。
// ok 表示是否成功，consumedTime 单独记录是否耗时。例如喝咖啡成功也不耗时。
// ============================================================
#include <string>
#include <utility>

class GameContext;

struct ActionResult {
    // ok 只回答“成功了吗”。默认 false 表示还没成功。
    bool ok = false;            // 执行成功了吗？
    // consumedTime 单独回答“花了游戏时间吗”。
    bool consumedTime = false; // 游戏时钟走了吗？
    std::string msg;           // 玩家看到的反馈
    // socialNpc 用来放人物编号。没和人互动时，这个位置留空。
    std::string socialNpc;     // 只有聊天和送礼才填入对方的编号

    // 调用者只选一个名字。两个真假值的对应关系集中在这里，不用在每条命令里背顺序。
    static ActionResult rejected(std::string reason) {
        return {false, false, std::move(reason), {}};  // 买不起书
    }

    // instant 表示做成了，游戏时钟不动。喝咖啡是这个例子。
    static ActionResult instant(std::string message) {
        return {true, false, std::move(message), {}};   // 喝咖啡，体力变，时钟不动
    }

    // timed 表示已经做成且花过时间。调用方不能再多扣一次。
    static ActionResult timed(std::string message, std::string npc = {}) {
        return {true, true, std::move(message), std::move(npc)}; // 买书、送礼
    }
};

class ICommand {
public:
    virtual ~ICommand() = default;

    virtual std::string name() const = 0;

    virtual ActionResult execute(GameContext& ctx) const = 0;
};
