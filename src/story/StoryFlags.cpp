// 功能导读  某段剧情已回答和该剧情的奖励已获得是不同事实。可以对照 lessonD 中婉拒邀请后的两次检查。
// 配套文件  include/story/StoryFlags.h
//
// D03  昀  分别记录已答和奖励
// 条件对象读取游戏状态。剧情标记把回答记录与具体奖励分开存放，查询与写入共用一套键名。
// 自测  婉拒后读档，核对不会再问，也没有折扣。
#include "story/StoryFlags.h"

#include "util/JsonUtil.h"

Json StoryFlags::toJson() const {
    Json arr = Json::array();
    // 存档时逐个把记号放进要保存的列表。
    for (const auto& f : flags_) arr.push_back(f);
    return Json{{"flags", arr}};
}

void StoryFlags::fromJson(const Json& j) {
    flags_.clear();
    if (!j.contains("flags") || !j["flags"].is_array()) return;
    for (const auto& f : j["flags"]) flags_.insert(f.get<std::string>());
}
