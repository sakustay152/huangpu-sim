// 功能导读  从 buildDefaultPriceChain 看组装顺序，再从外层 price 反向追进基础模型，最后沿返回路径观察各层如何修改价格。
// 跨文件追踪  F05。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/economy/PriceModels.h
//
// B04  铁  逐层计算商品中间价
// 基础模型先读取商品和地点系数。每层装饰器调用内层模型，再叠加本层的旺季、趋势或事件影响。
// 自测  沿同一件商品从最内层向外读，给每个乘数写上来源。
#include "economy/PriceModels.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
constexpr double kMinPrice = 1.0;
constexpr double kMaxPrice = 999999.0;
}

double BasePriceModel::price(const PriceContext& context) const {
    double locationFactor = 1.0;
    const auto it = context.goods.locFactor.find(context.location.id);
    if (it != context.goods.locFactor.end() && it->second > 0.0) locationFactor = it->second;
    return static_cast<double>(context.goods.basePrice) * locationFactor;
}

PriceDecorator::PriceDecorator(std::unique_ptr<IPriceModel> inner)
    : inner_(std::move(inner)) {
    if (!inner_) throw std::invalid_argument("PriceDecorator 不能包装空价格模型");
}

// F05.03  调用时从外往内问价，返回时再乘本层的系数。增加一种影响可以独立实现一个装饰器。
double PriceDecorator::price(const PriceContext& context) const {
    const double multiplier = factor(context);
    if (!std::isfinite(multiplier) || multiplier <= 0.0) return inner_->price(context);
    return inner_->price(context) * multiplier;
}

SeasonDecorator::SeasonDecorator(std::unique_ptr<IPriceModel> inner, double amplitude)
    : PriceDecorator(std::move(inner)), amplitude_(std::max(0.0, amplitude)) {}

double SeasonDecorator::factor(const PriceContext& context) const {
    if (std::find(context.goods.peakWeeks.begin(), context.goods.peakWeeks.end(), context.week)
        != context.goods.peakWeeks.end()) return 1.0 + amplitude_;
    return 1.0;
}

double TrendDecorator::factor(const PriceContext& context) const {
    return std::max(0.05, 1.0 + context.trend);
}

double EventShockDecorator::factor(const PriceContext& context) const {
    return std::isfinite(context.shockMult)
        ? std::clamp(context.shockMult, 0.2, 3.0) : 1.0;
}

double NoiseDecorator::factor(const PriceContext& context) const {
    return std::isfinite(context.noiseMult)
        ? std::clamp(context.noiseMult, 0.5, 1.5) : 1.0;
}

ClampDecorator::ClampDecorator(std::unique_ptr<IPriceModel> inner,
                               double minPrice, double maxPrice)
    : PriceDecorator(std::move(inner)),
      minPrice_(std::clamp(std::isfinite(minPrice) ? minPrice : kMinPrice, kMinPrice, 999999999.0)),
      maxPrice_(std::clamp(std::isfinite(maxPrice) ? maxPrice : kMaxPrice, minPrice_, 999999999.0)) {}

double ClampDecorator::price(const PriceContext& context) const {
    const double value = inner_->price(context);
    if (!std::isfinite(value)) return minPrice_;
    return std::round(std::clamp(value, minPrice_, maxPrice_));
}

std::unique_ptr<IPriceModel> buildDefaultPriceChain(const BalanceDef& balance,
                                                    double minPrice, double maxPrice) {
    // 先建立最基础的算价对象。
    // F05.01  先创建最里面的基础模型，负责读商品和地点。后面的每一层都实现相同的价格接口。
    std::unique_ptr<IPriceModel> model = std::make_unique<BasePriceModel>();
    // 再给它加上季节变化。move 表示把原对象交给新的一层管理。
    // F05.02  把旧模型的所有权移入新层。依次包上季节、趋势、事件和噪声，最外层限制范围。
    model = std::make_unique<SeasonDecorator>(std::move(model), balance.seasonAmp);
    model = std::make_unique<TrendDecorator>(std::move(model));
    model = std::make_unique<EventShockDecorator>(std::move(model));
    model = std::make_unique<NoiseDecorator>(std::move(model));
    // 最外层把结果限制在规定范围内。
    model = std::make_unique<ClampDecorator>(std::move(model), minPrice, maxPrice);
    return model;
}
