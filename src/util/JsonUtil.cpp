// 功能导读  从文件读到 JSON 后，仍需由调用者检查字段意义。比较可缺省参数和必须存在的编号怎么处理。
// 配套文件  include/util/JsonUtil.h
//
// A11  林  统一处理文本和数据转换
// 把读文件、获取字段和清理输入分别放进工具函数。调用者决定哪些缺失值可用默认值，哪些必须拒绝。
// 自测  试读一段首尾带空格的输入，再找无效数字的处理分支。
#include "util/JsonUtil.h"

#include <fstream>
#include <stdexcept>

namespace ju {

Json loadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("无法打开文件: " + path);
    try {
        // 处理配置文件时，另一个函数负责把文件内容读成 Json。
        Json j = Json::parse(in, nullptr, true, true); // 允许 // 注释（给策划数据用）
        return j;
    } catch (const std::exception& e) {
        throw std::runtime_error("JSON 解析失败 " + path + ": " + e.what());
    }
}

void saveFile(const std::string& path, const Json& j) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("无法写入文件: " + path);
    out << j.dump(2) << '\n';
    out.close();
    if (!out) throw std::runtime_error("写入未完成，请检查磁盘空间或权限");
}

} // namespace ju
