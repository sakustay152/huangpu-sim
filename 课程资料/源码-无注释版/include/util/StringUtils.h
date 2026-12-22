#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace strutil {
std::size_t displayWidth(const std::string& s);

std::string padRight(const std::string& s, std::size_t width);

std::vector<std::string> split(const std::string& s);

std::string trim(const std::string& s);

std::string toLower(std::string s);

std::optional<int> parseInt(std::string_view text);

}
