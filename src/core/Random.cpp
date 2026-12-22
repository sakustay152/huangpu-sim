// 功能导读  相同种子便于从头复现实验。想从存档中间继续，还要恢复已走到哪一步，参看 SaveManager::loadGame。
// 配套文件  include/core/Random.h
//
// A12  林  读档失败后保留当前进度
// 先构造候选对局，恢复各对象和随机状态。所有检查通过后才接管候选局，异常时恢复原先的随机状态。
// 自测  用测试中的损坏数据回退，再比较原局余额和下一次随机结果。
#include "core/Random.h"

#include "util/JsonUtil.h"

std::uint64_t Random::next() {
    // 每取一个新数，内部记住的位置也跟着改变。
    std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

int Random::range(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + static_cast<int>(next() % static_cast<std::uint64_t>(hi - lo + 1));
}

double Random::real() {
    return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0);
}

bool Random::chance(double p) {
    if (p >= 1.0) return true;
    if (p <= 0.0) return false;
    return real() < p;
}

double Random::uniform(double lo, double hi) {
    return lo + real() * (hi - lo);
}

Json Random::toJson() const {
    return Json{{"state", state_}};
}

void Random::fromJson(const Json& j) {
    state_ = ju::getOr(j, "state", state_);
}
