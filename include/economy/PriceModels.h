#pragma once

#include <memory>
#include "core/ConfigDefs.h"
#include "core/IPriceModel.h"

// 基础策略：基准价格 × 地点系数。
class BasePriceModel : public IPriceModel {
public:
    double price(const PriceContext& context) const override;
};

// 装饰器基类：在内层价格模型结果上继续叠加一个因子。
class PriceDecorator : public IPriceModel {
public:
    explicit PriceDecorator(std::unique_ptr<IPriceModel> inner);
    double price(const PriceContext& context) const override;

protected:
    virtual double factor(const PriceContext& context) const = 0;
    std::unique_ptr<IPriceModel> inner_;
};

class SeasonDecorator : public PriceDecorator {
public:
    SeasonDecorator(std::unique_ptr<IPriceModel> inner, double amplitude);
protected:
    double factor(const PriceContext& context) const override;
private:
    double amplitude_;
};

class TrendDecorator : public PriceDecorator {
public:
    using PriceDecorator::PriceDecorator;
protected:
    double factor(const PriceContext& context) const override;
};

class EventShockDecorator : public PriceDecorator {
public:
    using PriceDecorator::PriceDecorator;
protected:
    double factor(const PriceContext& context) const override;
};

// 保留参考仓库中旧类名 ShockDecorator，便于其他模块继续使用。
using ShockDecorator = EventShockDecorator;

class NoiseDecorator : public PriceDecorator {
public:
    using PriceDecorator::PriceDecorator;
protected:
    double factor(const PriceContext& context) const override;
};

class ClampDecorator : public PriceDecorator {
public:
    explicit ClampDecorator(std::unique_ptr<IPriceModel> inner,
                            double minPrice = 1.0, double maxPrice = 999999.0);
    double price(const PriceContext& context) const override;
protected:
    double factor(const PriceContext&) const override { return 1.0; }
private:
    double minPrice_;
    double maxPrice_;
};

std::unique_ptr<IPriceModel> buildDefaultPriceChain(const BalanceDef& balance,
                                                    double minPrice = 1.0,
                                                    double maxPrice = 999999.0);
