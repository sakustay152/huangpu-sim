// 功能导读  找到创建周、过期周和商品编号。这些字段决定消息什么时候可能影响市场，界面文本由另一方法生成。
//
// B08  铁  把同学的消息接到市场变化上
// 情报记录涉及的商品、时间和方向。生成消息、保存待生效内容、应用与失效各有不同入口。
// 自测  读取一条尚未生效的消息，检查保存后能否恢复。
#pragma once

#include <string>
#include "util/Json.h"

struct Rumor {
    std::string goodsId;
    std::string goodsName;
    std::string source = "室友";
    bool expectedUp = true;
    double accuracy = 0.8;
    // 记录这条消息是哪一周生成的。
    int createdWeek = 1;
    // 再记录哪一周之后失效。
    int expiresWeek = 2;

    bool valid() const noexcept { return !goodsId.empty(); }
    std::string text() const;
    Json toJson() const;
    static Rumor fromJson(const Json& value);
};
