#pragma once

#include <string>
#include <vector>
#include "economy/LocationGraph.h"

class TravelSystem {
public:
    explicit TravelSystem(const LocationGraph& graph) : graph_(graph) {}

    RoutePath quote(const std::string& from, const std::string& to) const;
    bool canTravel(const std::string& from, const std::string& to) const;
    std::string describe(const RoutePath& route) const;

private:
    const LocationGraph& graph_;
};
