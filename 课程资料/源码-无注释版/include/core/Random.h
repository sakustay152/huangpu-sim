#pragma once
#include <cstdint>
#include <vector>

#include "util/Json.h"

class Random {
public:
    explicit Random(std::uint64_t seed = 20260901ull) : state_(seed ? seed : 1) {}

    void reseed(std::uint64_t seed) { state_ = seed ? seed : 1; }

    std::uint64_t next();
    int range(int lo, int hi);
    double real();
    bool chance(double p);
    double uniform(double lo, double hi);

    template <typename T>
    const T& pick(const std::vector<T>& v) { return v[next() % v.size()]; }

    Json toJson() const;
    void fromJson(const Json& j);

private:
    std::uint64_t state_;
};
