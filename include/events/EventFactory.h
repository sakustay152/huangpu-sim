// 功能导读  从 events.json 选一个事件编号，按类型创建具体事件，再把条件和选项里的效果依次装入。
// 配套文件  src/events/EventFactory.cpp
//
// D02  昀  把故事配置变成对象
// 工厂按类型建立具体事件，把条件和选项效果组装进去。事件拥有这些对象，界面只读取问题和答案。
// 自测  找一条人物邀请，指出哪个字段管地点、哪个字段管奖励。
#pragma once
// ============================================================
// [events/EventFactory] 事件工厂（D 主责的机制；A 集成最小版）
// Factory 模式：events.json → GameEvent 继承树；
// 内容（文案/数值/条件/效果）全在 JSON，代码不硬编码。
// ============================================================
#include <memory>
#include <vector>

#include "util/Json.h"

class ConfigManager;
class GameEvent;

class EventFactory {
public:
    // 解析全部事件；任何引用错误（未知条件/效果/商品/NPC）直接抛异常
    static std::vector<std::unique_ptr<GameEvent>> buildAll(const ConfigManager& cfg);

private:
    // create 负责把一条文字资料变成程序能使用的事件对象。
    static std::unique_ptr<GameEvent> create(const Json& e, const ConfigManager& cfg);
};
