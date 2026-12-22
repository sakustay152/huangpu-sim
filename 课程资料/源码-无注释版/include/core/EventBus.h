#pragma once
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

    template <typename E>
    HandlerId subscribe(std::function<void(const E&)> handler) {
        const HandlerId id = nextId_++;
        auto eraser = [h = std::move(handler)](const void* p) {
            h(*static_cast<const E*>(p));
        };
        subs_[std::type_index(typeid(E))].push_back(Entry{id, std::move(eraser)});
        return id;
    }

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
        auto it = subs_.find(std::type_index(typeid(E)));
        if (it == subs_.end()) return;
        std::vector<Entry> snapshot = it->second;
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
