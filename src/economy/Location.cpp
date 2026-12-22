// 功能导读  这里根据地点定义提供名称等信息。移动后的当前位置保存在 GameContext 的 locationId 中。
// 配套文件  include/economy/Location.h
//
// B02  铁  判断地点间能否移动
// 地点记录有哪些活动与人物，路线描述地点之间的连接。路线查询与窗口的移动命令分别处理。
// 自测  沿一条已配置路线找两端编号，比较未知地点的返回值。
#include "economy/Location.h"

namespace { const std::string kEmpty; }

const std::string& Location::id() const noexcept { return definition_ ? definition_->id : kEmpty; }
// 有地点资料时就取名字，没有就交回空文字。
const std::string& Location::name() const noexcept { return definition_ ? definition_->name : kEmpty; }
const std::string& Location::description() const noexcept { return definition_ ? definition_->desc : kEmpty; }
int Location::defaultFare() const noexcept { return definition_ ? definition_->fare : 0; }
const std::string& Location::residentNpcId() const noexcept { return definition_ ? definition_->npcId : kEmpty; }
