// 功能导读  把每个地点当作一个点，每段道路当作一条有耗时和费用的边。best 保存当前最优代价，previous 负责还原路径。
// 跨文件追踪  F08。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/economy/LocationGraph.h
//
// B02  铁  判断地点间能否移动
// 地点记录有哪些活动与人物，路线描述地点之间的连接。路线查询与窗口的移动命令分别处理。
// 自测  沿一条已配置路线找两端编号，比较未知地点的返回值。
#include "economy/LocationGraph.h"

#include <algorithm>
#include <limits>
#include <queue>
#include <stdexcept>
#include "core/ConfigManager.h"
#include "util/JsonUtil.h"

LocationGraph::LocationGraph(const ConfigManager& config) : config_(&config) {
    for (const auto& location : config.locations()) {
        adjacency_[location.id] = {};
        names_[location.id] = location.name;
    }
    loadDefaultCampusRoutes(config);
}

LocationGraph::LocationGraph(const ConfigManager& config, const std::string& routeJsonPath) : config_(&config) {
    for (const auto& location : config.locations()) {
        adjacency_[location.id] = {};
        names_[location.id] = location.name;
    }
    loadRoutes(routeJsonPath, config);
}

bool LocationGraph::contains(const std::string& locationId) const {
    return adjacency_.find(locationId) != adjacency_.end();
}

Location LocationGraph::location(const std::string& locationId) const {
    return Location(config_ ? config_->location(locationId) : nullptr);
}

const std::string& LocationGraph::locationName(const std::string& locationId) const noexcept {
    static const std::string empty;
    const auto it = names_.find(locationId);
    return it == names_.end() ? empty : it->second;
}

std::vector<std::string> LocationGraph::locationIds() const {
    std::vector<std::string> ids;
    ids.reserve(adjacency_.size());
    for (const auto& entry : adjacency_) ids.push_back(entry.first);
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::vector<RouteEdge> LocationGraph::neighbors(const std::string& locationId) const {
    const auto it = adjacency_.find(locationId);
    return it == adjacency_.end() ? std::vector<RouteEdge>{} : it->second;
}

void LocationGraph::addUndirectedEdge(const RouteEdge& edge) {
    if (edge.from == edge.to || edge.minutes < 0 || edge.fare < 0) return;
    if (!contains(edge.from) || !contains(edge.to)) return;
    adjacency_[edge.from].push_back(edge);
    adjacency_[edge.to].push_back(RouteEdge{edge.to, edge.from, edge.minutes, edge.fare});
}

void LocationGraph::loadDefaultCampusRoutes(const ConfigManager& config) {
    // 未提供路线文件时使用一张合理的校园示意路网；分钟数为游戏参数，不代表官方测绘距离。
    const std::vector<RouteEdge> edges = {
        {"dorm", "canteen", 5, 2}, {"dorm", "store", 6, 2},
        {"dorm", "library", 8, 3}, {"dorm", "westgate", 12, 5},
        {"dorm", "club", 10, 4}, {"canteen", "store", 4, 2},
        {"canteen", "library", 7, 3}, {"canteen", "club", 7, 4},
        {"store", "library", 6, 3}, {"store", "westgate", 5, 3},
        {"store", "club", 8, 4}, {"library", "club", 5, 3},
        {"library", "westgate", 12, 5}, {"westgate", "club", 9, 4}
    };
    for (const auto& edge : edges) addUndirectedEdge(edge);
    // 若配置只有部分地点，未知端点会被 addUndirectedEdge 安全忽略。
    (void)config;
}

void LocationGraph::loadRoutes(const std::string& path, const ConfigManager& config) {
    const Json document = ju::loadFile(path);
    if (!document.is_object() || !document.contains("edges") || !document["edges"].is_array())
        throw std::runtime_error("location_routes.json 必须包含 edges 数组");
    for (const auto& item : document["edges"]) {
        const std::string from = ju::getOr<std::string>(item, "from", "");
        const std::string to = ju::getOr<std::string>(item, "to", "");
        const int minutes = ju::getOr<int>(item, "minutes", -1);
        const int fare = ju::getOr<int>(item, "fare", -1);
        if (!config.location(from) || !config.location(to))
            throw std::runtime_error("路线引用了不存在的地点: " + from + " -> " + to);
        if (minutes <= 0 || fare < 0)
            throw std::runtime_error("路线 minutes 必须大于 0，fare 不得小于 0: " + from + " -> " + to);
        addUndirectedEdge(RouteEdge{from, to, minutes, fare});
    }
}

RoutePath LocationGraph::shortestPath(const std::string& from, const std::string& to) const {
    RoutePath result;
    if (!contains(from) || !contains(to)) return result;
    // 如果起点和终点是同一处，下面几行直接给出无需走路的结果。
    if (from == to) {
        result.reachable = true;
        result.locationIds.push_back(from);
        return result;
    }

    struct Cost { int minutes; int fare; };
    struct State { int minutes; int fare; std::string id; };
    struct Later {
        bool operator()(const State& a, const State& b) const {
            // F08.06  优先队列先取累计时间最短的候选，耗时相同才比较车费。起终点相同时可直接返回。
            if (a.minutes != b.minutes) return a.minutes > b.minutes;
            return a.fare > b.fare;
        }
    };
    const int inf = std::numeric_limits<int>::max() / 4;
    std::unordered_map<std::string, Cost> best;
    std::unordered_map<std::string, std::string> previous;
    for (const auto& entry : adjacency_) best[entry.first] = {inf, inf};
    best[from] = {0, 0};

    std::priority_queue<State, std::vector<State>, Later> queue;
    queue.push({0, 0, from});
    while (!queue.empty()) {
        const State current = queue.top();
        queue.pop();
        const Cost known = best[current.id];
        if (current.minutes != known.minutes || current.fare != known.fare) continue;
        if (current.id == to) break;

        const auto it = adjacency_.find(current.id);
        if (it == adjacency_.end()) continue;
        for (const auto& edge : it->second) {
            const int nextMinutes = current.minutes + edge.minutes;
            const int nextFare = current.fare + edge.fare;
            Cost& old = best[edge.to];
            // F08.07  找到更快或同样快但更便宜的路径就替换记录，并记住从哪里来，供后面还原路线。
            if (nextMinutes < old.minutes || (nextMinutes == old.minutes && nextFare < old.fare)) {
                old = {nextMinutes, nextFare};
                previous[edge.to] = current.id;
                queue.push({nextMinutes, nextFare, edge.to});
            }
        }
    }

    if (best[to].minutes == inf) return result;
    result.reachable = true;
    result.totalMinutes = best[to].minutes;
    result.totalFare = best[to].fare;
    // F08.08  从终点依次找前驱，直到起点。这样可以同时交回总耗时、总车费和经过的地点。
    for (std::string cursor = to; !cursor.empty();) {
        result.locationIds.push_back(cursor);
        if (cursor == from) break;
        const auto it = previous.find(cursor);
        if (it == previous.end()) { result = RoutePath{}; return result; }
        cursor = it->second;
    }
    std::reverse(result.locationIds.begin(), result.locationIds.end());
    return result;
}
