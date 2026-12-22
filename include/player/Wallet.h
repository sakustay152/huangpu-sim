// 功能导读  先辨认普通消费 spend 和强制扣款 charge。前者可能失败，后者用于需要照常计入的费用。
// 跨文件追踪  F18。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  src/player/Wallet.cpp
//
// C01  玺  管理钱和体力的边界
// 钱包和体力对象分别封装增减规则。普通消费先检查余额，强制结算有独立路径。体力恢复不能超过当前上限。
// 自测  体力九十八时恢复八点，比较显示值和实际增加量。
#pragma once
// ============================================================
// [player/Wallet] 钱包（组员 C 主责；A 集成最小版）
// 封装：现金只能通过 add/spend 修改，spend 失败返回 false，
// 保证"钱不为负"这条不变量在唯一入口处成立（分工 7.4 单测点）。
// ============================================================
#include "core/ISaveable.h"

class Wallet : public ISaveable {
public:
    Wallet() = default;
    explicit Wallet(int money) : money_(money) {}

    int get() const { return money_; }
    bool canAfford(int amount) const { return money_ >= amount; }

    void add(int amount) { if (amount > 0) money_ += amount; }

    // 扣款：余额不足返回 false 且不扣（所有消费必须走这里）
    // spend 是花钱。amount 是这次要付的钱。bool 说明只会交回“成功”或“失败”。
    bool spend(int amount) {
        // 如果金额是负数，或者余额比要付的钱少，就拒绝。10 元够付 3 元，可以继续。
        // F18.01  普通消费先拒绝负数或超额请求。返回 false 的路径在减法之前，因此失败不会改变余额。
        if (amount < 0 || money_ < amount) return false;
        // 把要付的钱从余额里减掉，记住新余额。10 减 3，剩 7 元。
        money_ -= amount;
        // 交回 true，表示已经扣款成功。这一句不会再扣一次钱。
        return true;
    }

    // 强制扣款：可以扣成负数（炒股融资爆仓产生的债务）——唯一允许负债的入口
    // F18.02  强制扣费另有入口，正数费用直接从余额中扣除，余额可能为负。查账时先看调用了哪一种方法。
    void charge(int amount) { if (amount > 0) money_ -= amount; }

    Json toJson() const override { return Json{{"money", money_}}; }
    void fromJson(const Json& j) override;

private:
    int money_ = 0;
};
