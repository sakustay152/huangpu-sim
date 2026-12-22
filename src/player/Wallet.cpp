// 功能导读  先辨认普通消费 spend 和强制扣款 charge。前者可能失败，后者用于需要照常计入的费用。
// 配套文件  include/player/Wallet.h
//
// C01  玺  管理钱和体力的边界
// 钱包和体力对象分别封装增减规则。普通消费先检查余额，强制结算有独立路径。体力恢复不能超过当前上限。
// 自测  体力九十八时恢复八点，比较显示值和实际增加量。
#include "player/Wallet.h"

#include "util/JsonUtil.h"

void Wallet::fromJson(const Json& j) {
    int m = ju::getOr(j, "money", money_);
    // 读回存档时，如果读到负数，这里的钱包会先按 0 处理。
    money_ = m < 0 ? 0 : m; // 坏档兜底：现金永远不为负
}
