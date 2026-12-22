// 功能导读  独立的路线模块把查路交给地点图。游戏窗口实际移动时另走 Commands.cpp 里的 MoveCommand。
// 跨文件追踪  F08。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/economy/TravelSystem.h
//
// B02  铁  判断地点间能否移动
// 地点记录有哪些活动与人物，路线描述地点之间的连接。路线查询与窗口的移动命令分别处理。
// 自测  沿一条已配置路线找两端编号，比较未知地点的返回值。
#include "economy/TravelSystem.h"

#include <sstream>

RoutePath TravelSystem::quote(const std::string& from, const std::string& to) const {
    // 它把寻找最短路线的任务交给地图。
    // F08.05  以下是独立的路线查询。quote 委托地点图找路径，前面主窗口的 MoveCommand 没有调用它。
    return graph_.shortestPath(from, to);
}

bool TravelSystem::canTravel(const std::string& from, const std::string& to) const {
    return graph_.shortestPath(from, to).reachable;
}

std::string TravelSystem::describe(const RoutePath& route) const {
    if (!route.reachable) return "无法到达：地点不存在或路线未连通";
    if (route.locationIds.size() == 1) return "已经位于目的地，无需移动";
    std::ostringstream out;
    for (std::size_t i = 0; i < route.locationIds.size(); ++i) {
        if (i) out << " -> ";
        const std::string& name = graph_.locationName(route.locationIds[i]);
        out << (name.empty() ? route.locationIds[i] : name);
    }
    out << "，预计 " << route.totalMinutes << " 分钟，路费 ¥" << route.totalFare;
    return out.str();
}
