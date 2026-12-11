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
    const std::string& name() const noexcept;
    const std::string& description() const noexcept;
    int defaultFare() const noexcept;
    const std::string& residentNpcId() const noexcept;

private:
    const LocationDef* definition_ = nullptr;
};
