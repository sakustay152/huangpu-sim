// D05  昀  按事件类型组织候选项
// 加载时分别登记固定、随机和人物事件。人物邀请按好感门槛查看，随机抽取只给符合条件且不在冷却期的事件分票。
// 自测  两件事权重二和三，票号三属于第二件。再看人物邀请为何能跳过这次抽取。
#include "story/StoryArc.h"
#include "core/GameContext.h"
#include "events/GameEvent.h"
#include "story/StoryFlags.h"

void StoryArc::addStage(const NpcEvent& event) {
    // 找到第一段门槛更高的故事，插在它前面。同门槛保持配置文件里的顺序。
    // 先把位置放在开头。假设已经有一段门槛为 70 的故事。
    auto pos = stages_.begin();
    // 现在加入门槛为 40 的故事。70 小于等于 40 吗？不满足，所以位置留在开头。
    while (pos != stages_.end() && (*pos)->minAffinity <= event.minAffinity) ++pos;
    // 把 40 插在 70 前面。&event 表示取现有故事的地址。
    stages_.insert(pos, &event);
}

const NpcEvent* StoryArc::next(const GameContext& ctx, bool preview) const {
    const NpcEvent* upcoming = nullptr;
    for (const auto* story : stages_) {
        // 从第一段开始问。canTrigger 检查好感、地点、周次和完成记录。能发生就返回。
        if (story->canTrigger(ctx)) return story;
        // 预告只记第一段未答的故事。继续往后找，能立刻发生的故事优先。
        if (preview && !upcoming && !ctx.flags->hasAnswered(story->id))
            upcoming = story;
    }
    // 没有能立刻触发的故事时，预览交回提示，正式互动交回空指针。
    return upcoming;
}
