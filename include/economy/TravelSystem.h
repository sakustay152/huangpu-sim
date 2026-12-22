// 功能导读  独立的路线模块把查路交给地点图。游戏窗口实际移动时另走 Commands.cpp 里的 MoveCommand。
// 配套文件  src/economy/TravelSystem.cpp
//
// B02  铁  判断地点间能否移动
// 地点记录有哪些活动与人物，路线描述地点之间的连接。路线查询与窗口的移动命令分别处理。
// 自测  沿一条已配置路线找两端编号，比较未知地点的返回值。
#pragma once

#include <string>
#include <vector>
#include "economy/LocationGraph.h"

class TravelSystem {
public:
    explicit TravelSystem(const LocationGraph& graph) : graph_(graph) {}

    // quote 接收起点和终点，交回路线结果。
    RoutePath quote(const std::string& from, const std::string& to) const;
    bool canTravel(const std::string& from, const std::string& to) const;
    std::string describe(const RoutePath& route) const;

private:
    const LocationGraph& graph_;
};
