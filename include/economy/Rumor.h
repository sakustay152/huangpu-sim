#pragma once

#include <string>
#include "util/Json.h"

struct Rumor {
    std::string goodsId;
    std::string goodsName;
    std::string source = "室友";
    bool expectedUp = true;
    double accuracy = 0.8;
    int createdWeek = 1;
    int expiresWeek = 2;

    bool valid() const noexcept { return !goodsId.empty(); }
    std::string text() const;
    Json toJson() const;
    static Rumor fromJson(const Json& value);
};
