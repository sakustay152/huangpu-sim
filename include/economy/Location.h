// 功能导读  这里根据地点定义提供名称等信息。移动后的当前位置保存在 GameContext 的 locationId 中。
// 配套文件  src/economy/Location.cpp
//
// B02  铁  判断地点间能否移动
// 地点记录有哪些活动与人物，路线描述地点之间的连接。路线查询与窗口的移动命令分别处理。
// 自测  沿一条已配置路线找两端编号，比较未知地点的返回值。
#pragma once

#include <string>
#include "core/ConfigDefs.h"

class Location {
public:
    Location() = default;
    explicit Location(const LocationDef* definition) : definition_(definition) {}

    bool valid() const noexcept { return definition_ != nullptr; }
    const LocationDef* definition() const noexcept { return definition_; }
    const std::string& id() const noexcept;
    // name 让程序查看地点的中文名字。
    const std::string& name() const noexcept;
    const std::string& description() const noexcept;
    int defaultFare() const noexcept;
    const std::string& residentNpcId() const noexcept;

private:
    const LocationDef* definition_ = nullptr;
};
