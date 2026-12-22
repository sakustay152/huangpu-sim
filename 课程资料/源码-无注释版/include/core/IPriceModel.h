#pragma once
#include "core/ConfigDefs.h"

struct PriceContext {
    const GoodsDef& goods;
    const LocationDef& location;
    int week = 1;
    double trend = 0.0;
    double noiseMult = 1.0;
    double shockMult = 1.0;
};

class IPriceModel {
public:
    virtual ~IPriceModel() = default;

    virtual double price(const PriceContext& c) const = 0;
};
