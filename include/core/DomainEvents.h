// 功能导读  比较成交、行动和新周各自携带的字段。发布方填好一份消息，EventBus 让关心该类型的对象接收它。
//
// A06  林  让成交结果通知其他对象
// 发送方构造消息，总线按消息类型寻找订阅者并调用回调。订阅编号用来单独取消一份订阅。
// 自测  从一笔成交追到记账动作，找出注册、发布和退订的位置。
#pragma once
// ============================================================
// [core/DomainEvents] 领域事件载荷（组长 A 维护）
// 这些结构体是 EventBus 上流动的"消息"，订阅方只依赖消息本身，
// 不依赖发布方 —— 这就是 Observer 模式解耦的关键。
// ============================================================
#include <string>

// 一笔交易成交（发布者：TradeSystem；订阅者：玩家账本、日后 UI 刷新）
// 这是成交消息的格式，相当于一张有几栏内容的收据。
struct TradeCompletedEvent {
    std::string goodsId;
    // qty 是数量。买一本时，消息里这个位置填 1。
    int qty = 0;
    // total 是这一笔的总金额。若花 40 元，这里填 40。
    int total = 0;     // 总金额（买为支出、卖为收入）
    bool isBuy = false;
};

// 新的一周开始（发布者：WeekSettlement；订阅者：日后 UI 刷新行情/周报）
struct WeekStartedEvent {
    int week = 1;
};

// 结局已判定（发布者：Game；订阅者：结局画面、统计）
struct EndingDecidedEvent {
    std::string endingId;
    std::string title;
};

// 一次行动完成（发布者：Session；订阅者：日后统计/回放）
struct ActionTakenEvent {
    std::string actionName;
};
