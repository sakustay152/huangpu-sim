// 功能导读  从 PriceContext 看一次询价需要哪些输入。PriceModels.cpp 中多个对象可以嵌套，是因为都能通过同一个接口求价。
//
// B04  铁  逐层计算商品中间价
// 基础模型先读取商品和地点系数。每层装饰器调用内层模型，再叠加本层的旺季、趋势或事件影响。
// 自测  沿同一件商品从最内层向外读，给每个乘数写上来源。
#pragma once
// ============================================================
// [core/IPriceModel] 价格模型接口（组长 A 维护，W1 冻结接口；B 实现）
// 分工 7.3：mid = base × location × season × trend × noise × shock
// 用"策略 + 装饰器"叠加价格因子，避免一个巨型公式：
//   BasePriceModel → SeasonDecorator → TrendDecorator
//                 → ShockDecorator → NoiseDecorator → ClampDecorator
// 每个因子一个类，新增因子不改旧代码（开闭原则）。
// ============================================================
#include "core/ConfigDefs.h"

struct PriceContext {
    const GoodsDef& goods;       // 商品定义
    const LocationDef& location; // 所在地点
    // 先记住现在是第几周。季节变化会用到它。
    int week = 1;                // 学期第几周
    double trend = 0.0;          // 本周趋势（-trendAmp ~ +trendAmp）
    double noiseMult = 1.0;      // 当日噪声乘数（≈1）
    double shockMult = 1.0;      // 事件冲击乘数（≈1）
};

class IPriceModel {
public:
    virtual ~IPriceModel() = default;

    // 返回该商品在该地点、该上下文下的"中间价"（未加价差）
    virtual double price(const PriceContext& c) const = 0;
};
