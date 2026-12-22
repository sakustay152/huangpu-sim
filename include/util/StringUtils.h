// 功能导读  用输入 b 2 max 跟读拆词和整数转换。写错序号如何反馈由 MarketTradeCommand::fromInput 决定。
// 配套文件  src/util/StringUtils.cpp
//
// A11  林  统一处理文本和数据转换
// 把读文件、获取字段和清理输入分别放进工具函数。调用者决定哪些缺失值可用默认值，哪些必须拒绝。
// 自测  试读一段首尾带空格的输入，再找无效数字的处理分支。
#pragma once
// ============================================================
// [util/StringUtils] 字符串工具（组长 A 维护）
// 重点：中文按 2 列宽计算，用于计算文字宽度
// ============================================================
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace strutil {

// UTF-8 字符串的终端显示宽度：ASCII 记 1，中日韩等全角记 2
std::size_t displayWidth(const std::string& s);

// 右侧补空格到指定显示宽度（超出则原样返回）
std::string padRight(const std::string& s, std::size_t width);

// 按任意空白切分
std::vector<std::string> split(const std::string& s);

// 去首尾空白
std::string trim(const std::string& s);

// 转小写（仅 ASCII）
std::string toLower(std::string s);

// 完整解析十进制整数，拒绝多余字符和超出 int 的值。
// 这个读整数的函数可能成功，也可能交不出数字。optional 表达的就是这两种情况。
std::optional<int> parseInt(std::string_view text);

} // namespace strutil
