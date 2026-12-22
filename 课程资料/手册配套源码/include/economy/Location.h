// B02  铁  判断地点间能否移动
// 地点记录有哪些活动与人物，路线描述地点之间的连接。移动逻辑先查目的地和路线，再结合行动条件判断。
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
