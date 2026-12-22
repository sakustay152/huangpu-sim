// 功能导读  把每个地点当作一个点，每段道路当作一条有耗时和费用的边。best 保存当前最优代价，previous 负责还原路径。
// 配套文件  src/economy/LocationGraph.cpp
//
// B02  铁  判断地点间能否移动
// 地点记录有哪些活动与人物，路线描述地点之间的连接。路线查询与窗口的移动命令分别处理。
// 自测  沿一条已配置路线找两端编号，比较未知地点的返回值。
#pragma once

#include <string>
#include <unordered_map>
#include <vector>
#include "economy/Location.h"

class ConfigManager;

struct RouteEdge {
    std::string from;
    std::string to;
    // 每段路都用整数记录要走多少分钟。
    int minutes = 0;
    int fare = 0;
};

struct RoutePath {
    bool reachable = false;
    std::vector<std::string> locationIds;
    int totalMinutes = 0;
    int totalFare = 0;
};

// 地点拓扑与价格/商品配置分离；路线可由 data/location_routes.json 数据驱动。
class LocationGraph {
public:
    explicit LocationGraph(const ConfigManager& config);
    LocationGraph(const ConfigManager& config, const std::string& routeJsonPath);

    bool contains(const std::string& locationId) const;
    Location location(const std::string& locationId) const;
    const std::string& locationName(const std::string& locationId) const noexcept;
    std::vector<std::string> locationIds() const;
    std::vector<RouteEdge> neighbors(const std::string& locationId) const;
    RoutePath shortestPath(const std::string& from, const std::string& to) const;

private:
    std::unordered_map<std::string, std::vector<RouteEdge>> adjacency_;
    std::unordered_map<std::string, std::string> names_;
    const ConfigManager* config_ = nullptr;
    void addUndirectedEdge(const RouteEdge& edge);
    void loadDefaultCampusRoutes(const ConfigManager& config);
    void loadRoutes(const std::string& path, const ConfigManager& config);
};
