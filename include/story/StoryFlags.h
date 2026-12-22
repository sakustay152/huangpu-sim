// 功能导读  某段剧情已回答和该剧情的奖励已获得是不同事实。可以对照 lessonD 中婉拒邀请后的两次检查。
// 配套文件  src/story/StoryFlags.cpp
//
// D03  昀  分别记录已答和奖励
// 条件对象读取游戏状态。剧情标记把回答记录与具体奖励分开存放，查询与写入共用一套键名。
// 自测  婉拒后读档，核对不会再问，也没有折扣。
#pragma once
// ============================================================
// [story/StoryFlags] 剧情 flag（组员 D 主责；A 集成最小版）
// 一学期里"发生过什么"的集合：社团、借钱、内部票……
// 结局判定与事件触发条件都读它。
// ============================================================
#include <set>
#include <string>

#include "core/ISaveable.h"

class StoryFlags : public ISaveable {
public:
    bool has(const std::string& flag) const { return flags_.count(flag) > 0; }
    // 有些故事还会做记号。set 会把记号放入集合。
    void set(const std::string& flag) { flags_.insert(flag); }
    void erase(const std::string& flag) { flags_.erase(flag); }
    const std::set<std::string>& all() const { return flags_; }

    // “答过邀请”和“拿到奖励”是两件事。只有前者带 evt_done_ 前缀。
    // hasAnswered 用来问“上次回答过吗”。回答过就返回 true。
    bool hasAnswered(const std::string& id) const { return has(answerKey(id)); }
    // markAnswered 记下已经回答。答应和婉拒都会经过这里。
    void markAnswered(const std::string& id) { set(answerKey(id)); }

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    // 把 evt_done_ 和故事编号拼起来。比如 evt_done_senior_notes。存档里仍用原来的名字。
    static std::string answerKey(const std::string& id) { return "evt_done_" + id; }
    std::set<std::string> flags_;
};
