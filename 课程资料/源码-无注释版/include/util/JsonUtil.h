#pragma once
#include <string>
#include "util/Json.h"

namespace ju {
template <typename T>
T getOr(const Json& j, const char* key, T def) {
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def;
    try {
        return it->get<T>();
    } catch (...) {
        return def;
    }
}

Json loadFile(const std::string& path);

void saveFile(const std::string& path, const Json& j);

}
