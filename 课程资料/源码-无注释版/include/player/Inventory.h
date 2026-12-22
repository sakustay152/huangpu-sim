#pragma once
#include <string>
#include <vector>

#include "core/ISaveable.h"

class Inventory : public ISaveable {
public:
    struct Item {
        std::string goodsId;
        int qty = 0;
        int slotsPer = 1;
        double avgCost = 0.0;
    };

    explicit Inventory(int capacity) : capacity_(capacity) {}

    int capacity() const { return capacity_; }
    int usedSlots() const;
    int freeSlots() const { return capacity_ - usedSlots(); }
    bool canFit(int qty, int slotsPer) const { return qty * slotsPer <= freeSlots(); }

    const Item* find(const std::string& goodsId) const;
    Item* findMutable(const std::string& goodsId);
    const std::vector<Item>& items() const { return items_; }
    bool empty() const { return items_.empty(); }

    void add(const std::string& goodsId, int qty, double unitCost, int slotsPer);

    bool remove(const std::string& goodsId, int qty);

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    int capacity_;
    std::vector<Item> items_;
};
