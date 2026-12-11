#pragma once

#include <string>
#include <unordered_map>
#include <vector>
#include "economy/Location.h"

class ConfigManager;

struct RouteEdge {
    std::string from;
    std::string to;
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
