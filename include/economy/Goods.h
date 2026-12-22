// 功能导读  同一种商品用编号关联多个地点。先看 find 按编号取定义，再看 availableAt 如何筛选，实际扣库存要查 Market。
// 配套文件  src/economy/Goods.cpp
//
// B01  铁  按编号找到一件商品
// 商品定义描述基础价格、占格和可售地点。查询按稳定编号关联不同文件，库存和成交价由其他对象动态计算。
// 自测  把教材的定义与当天的实际库存并排比较。
#pragma once

#include <string>
#include <vector>
#include "core/ConfigDefs.h"

class ConfigManager;

enum class GoodsCategory {
    // 这项代表教材资料这一类商品。
    TextbookMaterials,
    FoodDrink,
    DailyNecessities,
    DigitalAccessories,
    CulturalCreative,
    SecondHand,
    Unknown
};

GoodsCategory goodsCategoryFromString(const std::string& value);
const char* goodsCategoryName(GoodsCategory category) noexcept;

// Goods 是 GoodsDef 的只读领域视图；数据仍由 A 负责的 ConfigManager 统一持有。
class Goods {
public:
    Goods() = default;
    explicit Goods(const GoodsDef* definition) : definition_(definition) {}

    bool valid() const noexcept { return definition_ != nullptr; }
    const GoodsDef* definition() const noexcept { return definition_; }
    const std::string& id() const noexcept;
    const std::string& name() const noexcept;
    const std::string& description() const noexcept;
    const std::string& categoryText() const noexcept;
    GoodsCategory category() const noexcept;
    int basePrice() const noexcept;
    double spread() const noexcept;
    int slots() const noexcept;
    int dailyLimit() const noexcept;
    bool soldAt(const std::string& locationId) const;

private:
    const GoodsDef* definition_ = nullptr;
};

// GoodsDatabase 不复制配置数据，避免与 ConfigManager 中的 GoodsDef 出现双份状态。
class GoodsDatabase {
public:
    explicit GoodsDatabase(const ConfigManager& config) : config_(config) {}

    Goods find(const std::string& id) const;
    std::vector<Goods> all() const;
    std::vector<Goods> byCategory(GoodsCategory category) const;
    std::vector<Goods> availableAt(const std::string& locationId) const;
    std::vector<GoodsCategory> categories() const;
    bool validate(std::string* reason = nullptr) const;

private:
    const ConfigManager& config_;
};
