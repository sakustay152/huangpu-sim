// A12  林  读档失败后保留当前进度
// 先构造候选对局，恢复各对象和随机状态。所有检查通过后才接管候选局，异常时恢复原先的随机状态。
// 自测  用测试中的损坏数据回退，再比较原局余额和下一次随机结果。
#pragma once
// ============================================================
// [core/ISaveable] 存档接口（组长 A 维护，W1 冻结接口）
// 分工 8.1：所有需要进存档的系统实现本接口；
// SaveManager 只认 ISaveable，不关心具体是哪个系统。
// ============================================================
#include "util/Json.h"

class ISaveable {
public:
    virtual ~ISaveable() = default;

    // 序列化本系统的全部状态
    // toJson 把对象的状态整理成能保存的资料。
    virtual Json toJson() const = 0;

    // 从存档恢复状态（只恢复自身，不碰别的系统）
    virtual void fromJson(const Json& j) = 0;
};
