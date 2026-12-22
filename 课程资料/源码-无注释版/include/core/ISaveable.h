#pragma once
#include "util/Json.h"

class ISaveable {
public:
    virtual ~ISaveable() = default;

    virtual Json toJson() const = 0;

    virtual void fromJson(const Json& j) = 0;
};
