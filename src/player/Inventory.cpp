// 功能导读  商品编号用来合并同类项。添加时按数量重算平均成本，移除时数量归零就删除整行。
// 跨文件追踪  F06、F07。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/player/Inventory.h
//
// C02  玺  把重复购入的物品合并
// 已有同种商品时，按数量加权计算成本。移除最后一件时删除整条记录，容量由交易前的检查控制。
// 自测  两本各十元，再加一本十六元，算出平均十二元。
#include "player/Inventory.h"

#include "util/JsonUtil.h"

int Inventory::usedSlots() const {
    int s = 0;
    for (const auto& it : items_) s += it.qty * it.slotsPer;
    return s;
}

const Inventory::Item* Inventory::find(const std::string& goodsId) const {
    for (const auto& it : items_)
        if (it.goodsId == goodsId) return &it;
    return nullptr;
}

Inventory::Item* Inventory::findMutable(const std::string& goodsId) {
    for (auto& it : items_)
        if (it.goodsId == goodsId) return &it;
    return nullptr;
}

void Inventory::add(const std::string& goodsId, int qty, double unitCost, int slotsPer) {
    // 加入的数量小于或等于 0，就不做后面的事。
    if (qty <= 0) return;
    // 在背包中找同一种商品。找到时，it 就指向这条记录。
    Item* it = findMutable(goodsId);
    if (it) {
        // 先算旧书总价 10 乘 2，再加新书的 16 元。共 36 元。
        // F06.10  假设旧书两本、每本 10，新书一本 16。合并总成本为 36，更新数量为 3 后，平均成本为 12。
        double totalCost = it->avgCost * it->qty + unitCost * qty;
        // 把数量从 2 本改为 3 本。
        it->qty += qty;
        // 36 除以更新后的 3，得到新的平均成本 12 元。
        it->avgCost = totalCost / it->qty;
    } else {
        // 若原来一本都没有，就新加一条记录。
        items_.push_back({goodsId, qty, slotsPer, unitCost});
    }
}

bool Inventory::remove(const std::string& goodsId, int qty) {
    // 换个动作，拿走书。数量为零或负数时直接拒绝，背包里的书不会变多。
    if (qty <= 0) return false;
    // it 指向正在看的那一摞。删掉它后马上返回，不再使用这个位置。
    for (auto it = items_.begin(); it != items_.end(); ++it) {
        if (it->goodsId != goodsId) continue;
        // 只有 3 本却想拿走 4 本，也在这里拒绝。
        if (it->qty < qty) return false;
        // 如果只拿 1 本，3 减 1 还剩 2 本。
        it->qty -= qty;
        // 假如一次拿走全部 3 本，这一摞就空了。erase 会把空记录从清单里删掉。
        // F07.03  数量变成零时删掉整行并立即返回，循环不会再使用已经失效的迭代器。
        if (it->qty == 0) items_.erase(it);
        return true;
    }
    return false;
}

Json Inventory::toJson() const {
    Json arr = Json::array();
    for (const auto& it : items_) {
        arr.push_back(Json{
            {"goodsId", it.goodsId},
            {"qty", it.qty},
            {"slotsPer", it.slotsPer},
            {"avgCost", it.avgCost},
        });
    }
    return Json{{"capacity", capacity_}, {"items", arr}};
}

void Inventory::fromJson(const Json& j) {
    capacity_ = ju::getOr(j, "capacity", capacity_);
    items_.clear();
    if (!j.contains("items") || !j["items"].is_array()) return;
    for (const auto& e : j["items"]) {
        Item it;
        it.goodsId  = ju::getOr<std::string>(e, "goodsId", "");
        it.qty      = ju::getOr(e, "qty", 0);
        it.slotsPer = ju::getOr(e, "slotsPer", 1);
        it.avgCost  = ju::getOr(e, "avgCost", 0.0);
        if (!it.goodsId.empty() && it.qty > 0) items_.push_back(std::move(it));
    }
}
