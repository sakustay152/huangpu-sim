// 功能导读  同一人物的多个阶段按顺序查找。preview 允许预告尚未达到条件的故事，真实触发仍需通过条件检查。
// 配套文件  src/story/StoryArc.cpp
//
// D05  昀  按事件类型组织候选项
// 加载时分别登记固定、随机和人物事件。人物邀请按好感门槛查看，随机抽取只给符合条件且不在冷却期的事件分票。
// 自测  两件事权重二和三，票号三属于第二件。再看人物邀请为何能跳过这次抽取。
#pragma once
#include <vector>

class GameContext;
class NpcEvent;

// 编号已经保存在调度器的映射里。剧情线只保存这个人的故事，例如陈默的 40、70 两段。
class StoryArc {
public:
    void addStage(const NpcEvent& event);
    const NpcEvent* next(const GameContext& ctx, bool preview) const;

private:
    // 事件由 EventScheduler 保管。这里只记地址，直接读事件自己的好感门槛。
    // 星号表示指针。这里只能读指针指向的故事，不能通过它修改故事。
    std::vector<const NpcEvent*> stages_;
};
