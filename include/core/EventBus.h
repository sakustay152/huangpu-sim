// 功能导读  对照 GameContext::wireSubscriptions 和 TradeSystem::buy。前者登记函数，后者发布成交消息，中间通过事件类型匹配。
// 跨文件追踪  F07。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
//
// A06  林  让成交结果通知其他对象
// 发送方构造消息，总线按消息类型寻找订阅者并调用回调。订阅编号用来单独取消一份订阅。
// 自测  从一笔成交追到记账动作，找出注册、发布和退订的位置。
#pragma once
// ============================================================
// [core/EventBus] 观察者模式事件总线（组长 A 维护，W1 冻结）
// 分工 7.2：交易完成、周结算、事件触发、结局等通过 EventBus 广播，
// UI（E）订阅刷新，不产生反向依赖。类型安全：按事件类型订阅/发布。
// ============================================================
#include <algorithm>
#include <cstdint>
#include <functional>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

class EventBus {
public:
    using HandlerId = std::uint64_t;

    EventBus() = default;
    EventBus(const EventBus&) = delete;
    EventBus& operator=(const EventBus&) = delete;

    // 返回句柄：订阅方析构时必须 unsubscribe，否则会留下悬垂捕获（GameContext 已有教训）
    template <typename E>
    HandlerId subscribe(std::function<void(const E&)> handler) {
        const HandlerId id = nextId_++;
        auto eraser = [h = std::move(handler)](const void* p) {
            h(*static_cast<const E*>(p));
        };
        subs_[std::type_index(typeid(E))].push_back(Entry{id, std::move(eraser)});
        return id;
    }

    // 退订：按句柄扫一遍所有事件类型（订阅数很少，线性足够）
    void unsubscribe(HandlerId id) {
        for (auto& kv : subs_) {
            auto& handlers = kv.second;
            handlers.erase(
                std::remove_if(handlers.begin(), handlers.end(),
                               [id](const Entry& e) { return e.id == id; }),
                handlers.end());
        }
    }

    template <typename E>
    void publish(const E& event) {
        // 按消息种类寻找登记过的接收者。
        // F07.05  模板参数 E 代表这条消息的类型。用类型作键，只取为这一类消息登记的函数。
        auto it = subs_.find(std::type_index(typeid(E)));
        if (it == subs_.end()) return;
        // 拷贝一份，允许处理器内部再订阅/取消订阅而不破坏迭代
        // 先复制一份接收者名单，避免通知中途名单改变而打乱顺序。
        // F07.06  复制当前回调列表再遍历。回调执行期间即使有人改动原列表，也不会破坏本次遍历。
        std::vector<Entry> snapshot = it->second;
        // 逐个通知名单上的接收者。玩家的账本就是其中一个。
        for (const auto& e : snapshot) e.fn(&event);
    }

private:
    using Handler = std::function<void(const void*)>;
    struct Entry {
        HandlerId id = 0;
        Handler fn;
    };
    std::unordered_map<std::type_index, std::vector<Entry>> subs_;
    HandlerId nextId_ = 1;
};
