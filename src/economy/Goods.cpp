// 功能导读  同一种商品用编号关联多个地点。先看 find 按编号取定义，再看 availableAt 如何筛选，实际扣库存要查 Market。
// 配套文件  include/economy/Goods.h
//
// B01  铁  按编号找到一件商品
// 商品定义描述基础价格、占格和可售地点。查询按稳定编号关联不同文件，库存和成交价由其他对象动态计算。
// 自测  把教材的定义与当天的实际库存并排比较。
#include "economy/Goods.h"

#include <algorithm>
#include <set>
#include "core/ConfigManager.h"

namespace {
const std::string kEmpty;
}

GoodsCategory goodsCategoryFromString(const std::string& value) {
    if (value == "教材资料") return GoodsCategory::TextbookMaterials;
    if (value == "饮品零食") return GoodsCategory::FoodDrink;
    if (value == "日用应急") return GoodsCategory::DailyNecessities;
    if (value == "数码配件") return GoodsCategory::DigitalAccessories;
    if (value == "活动文创") return GoodsCategory::CulturalCreative;
    if (value == "大件二手") return GoodsCategory::SecondHand;
    return GoodsCategory::Unknown;
}

const char* goodsCategoryName(GoodsCategory category) noexcept {
    switch (category) {
    case GoodsCategory::TextbookMaterials: return "教材资料";
    case GoodsCategory::FoodDrink: return "饮品零食";
    case GoodsCategory::DailyNecessities: return "日用应急";
    case GoodsCategory::DigitalAccessories: return "数码配件";
    case GoodsCategory::CulturalCreative: return "活动文创";
    case GoodsCategory::SecondHand: return "大件二手";
    default: return "未知品类";
    }
}

const std::string& Goods::id() const noexcept { return definition_ ? definition_->id : kEmpty; }
const std::string& Goods::name() const noexcept { return definition_ ? definition_->name : kEmpty; }
const std::string& Goods::description() const noexcept { return definition_ ? definition_->desc : kEmpty; }
const std::string& Goods::categoryText() const noexcept { return definition_ ? definition_->category : kEmpty; }
GoodsCategory Goods::category() const noexcept { return definition_ ? goodsCategoryFromString(definition_->category) : GoodsCategory::Unknown; }
int Goods::basePrice() const noexcept { return definition_ ? definition_->basePrice : 0; }
double Goods::spread() const noexcept { return definition_ ? definition_->spread : 0.0; }
int Goods::slots() const noexcept { return definition_ ? definition_->slots : 0; }
int Goods::dailyLimit() const noexcept { return definition_ ? definition_->limitPerDay : 0; }

bool Goods::soldAt(const std::string& locationId) const {
    if (!definition_) return false;
    return std::find(definition_->soldAt.begin(), definition_->soldAt.end(), locationId) != definition_->soldAt.end();
}

Goods GoodsDatabase::find(const std::string& id) const {
    return Goods(config_.goods(id));
}

std::vector<Goods> GoodsDatabase::all() const {
    std::vector<Goods> result;
    result.reserve(config_.goods().size());
    for (const auto& item : config_.goods()) result.emplace_back(&item);
    return result;
}

std::vector<Goods> GoodsDatabase::byCategory(GoodsCategory category) const {
    std::vector<Goods> result;
    for (const auto& item : config_.goods()) {
        if (goodsCategoryFromString(item.category) == category) result.emplace_back(&item);
    }
    return result;
}

std::vector<Goods> GoodsDatabase::availableAt(const std::string& locationId) const {
    std::vector<Goods> result;
    // 程序逐个查看商品。
    for (const auto& item : config_.goods()) {
        // 在每件商品的出售地点里查找当前位置。
        if (std::find(item.soldAt.begin(), item.soldAt.end(), locationId) != item.soldAt.end())
            // 找到了，才把它加入当前地点的商品清单。
            result.emplace_back(&item);
    }
    return result;
}

std::vector<GoodsCategory> GoodsDatabase::categories() const {
    std::set<GoodsCategory> unique;
    for (const auto& item : config_.goods()) unique.insert(goodsCategoryFromString(item.category));
    return std::vector<GoodsCategory>(unique.begin(), unique.end());
}

bool GoodsDatabase::validate(std::string* reason) const {
    auto fail = [reason](const std::string& message) {
        if (reason) *reason = message;
        return false;
    };
    if (config_.goods().empty()) return fail("商品数据库为空");
    std::set<std::string> ids;
    for (const auto& item : config_.goods()) {
        if (item.id.empty() || !ids.insert(item.id).second) return fail("商品 ID 为空或重复: " + item.id);
        if (item.name.empty()) return fail("商品名称为空: " + item.id);
        if (goodsCategoryFromString(item.category) == GoodsCategory::Unknown)
            return fail("商品品类不在规定的六类之中: " + item.id);
        if (item.basePrice <= 0) return fail("商品基准价必须大于 0: " + item.id);
        if (item.slots <= 0) return fail("商品占格必须大于 0: " + item.id);
        if (item.limitPerDay <= 0) return fail("商品每日限购必须大于 0: " + item.id);
        if (item.spread < 0.0 || item.spread >= 1.0) return fail("商品价差比例不合法: " + item.id);
        if (item.soldAt.empty()) return fail("商品至少需要一个销售地点: " + item.id);
        for (const auto& place : item.soldAt) {
            if (!config_.location(place)) return fail("商品引用了不存在的地点: " + item.id + " -> " + place);
        }
        for (const auto& factor : item.locFactor) {
            if (!config_.location(factor.first)) return fail("商品地点系数引用了不存在的地点: " + item.id + " -> " + factor.first);
            if (factor.second <= 0.0) return fail("商品地点系数必须大于 0: " + item.id);
        }
    }
    if (reason) reason->clear();
    return true;
}
