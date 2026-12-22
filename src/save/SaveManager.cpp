// 功能导读  从存档槽追至文件路径，再区分读取 JSON、验证数据和替换游戏三个动作。替换发生在窗口一侧。
// 跨文件追踪  F17。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  include/save/SaveManager.h
//
// A12  林  读档失败后保留当前进度
// 先构造候选对局，恢复各对象和随机状态。所有检查通过后才接管候选局，异常时恢复原先的随机状态。
// 自测  用测试中的损坏数据回退，再比较原局余额和下一次随机结果。
#include "save/SaveManager.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <limits>
#include <stdexcept>

#include "core/ConfigManager.h"
#include "core/GameContext.h"
#include "core/Random.h"
#include "player/Player.h"
#include "story/StoryFlags.h"
#include "time/TimeSystem.h"
#include "util/JsonUtil.h"

namespace fs = std::filesystem;

namespace {
bool integerIn(const Json& value, int lo, int hi) {
    return value.is_number_integer() && value >= lo && value <= hi;
}

// 第一版行动点存档没有 day 和 hour，TimeSystem 会补成周一早上。
void validateGame(const Json& data, const ConfigManager& config) {
    if (!data.contains("player") || !data["player"].contains("wallet") ||
        !data["player"]["wallet"].contains("money") ||
        !integerIn(data["player"]["wallet"]["money"], std::numeric_limits<int>::min(),
                   std::numeric_limits<int>::max()))
        throw std::runtime_error("角色或钱包数据不完整");
    if (!data.contains("time") || !data["time"].contains("week"))
        throw std::runtime_error("缺少学期进度");
    const auto& time = data["time"];
    if (!integerIn(time["week"], 1, config.balance().weeks + 1) ||
        (time.contains("day") && !integerIn(time["day"], 0, 6)) ||
        (time.contains("hour") && !integerIn(time["hour"], TimeSystem::kWakeHour,
                                           TimeSystem::kCurfewHour - 1)))
        throw std::runtime_error("周次、星期或时刻超出范围");
    if (data.contains("rng") && (!data["rng"].contains("state") ||
        !data["rng"]["state"].is_number_unsigned()))
        throw std::runtime_error("随机状态无效");
}
} // namespace

bool SaveManager::saveGame(int slot, const GameContext& ctx, std::string& err) {
    Json data = ctx.toJson();
    data["version"] = 1;
    data["rng"] = ctx.rng.toJson();
    data["meta"]["week"] = ctx.time->week();
    data["meta"]["money"] = ctx.player->wallet().get();
    data["meta"]["skill"] = ctx.player->stockSkill();
    data["meta"]["completed"] = ctx.hasEnded();
    return save(slot, data, &err);
}

std::unique_ptr<GameContext> SaveManager::loadGame(int slot, const ConfigManager& config,
                                                    Random& rng, EventBus& bus, std::string& err) {
    const Json data = load(slot, &err);
    if (data.is_null()) return nullptr;
    // 读存档前，先记住随机数原来走到了哪一步。
    // F17.04  备份共享随机数对象的状态。即使临时对局随后被销毁，单靠析构也无法撤销外部对象的变化。
    const Json previous = rng.toJson();
    try {
        validateGame(data, config);
        // 先建一个用来尝试恢复的对局，叫 candidate。
        // F17.05  基础校验通过后，用原配置新建候选局，在这个独立对象里尝试还原各子系统。
        auto candidate = std::make_unique<GameContext>(config, rng, bus);
        candidate->loadFromJson(data);
        rng.fromJson(data.contains("rng") ? data["rng"] : previous);
        return candidate;
    } catch (const std::exception& e) {
        // 若恢复途中出错，就把随机数恢复到先前记下的位置。
        // F17.07  只有抛出异常才走这一行。恢复原随机状态并返回空指针，调用方无需替换正在玩的对局。
        rng.fromJson(previous);
        err = e.what();
        // 交回空指针，告诉外面“没有成功读到新局”。
        return nullptr;
    }
}

std::string SaveManager::pathFor(int slot) const {
    return dir_ + "/slot" + std::to_string(slot) + ".json";
}

void SaveManager::ensureDir() const {
    std::error_code ec;
    fs::create_directories(dir_, ec); // 已存在也不报错
}

bool SaveManager::save(int slot, const Json& data, std::string* err) {
    ensureDir();
    const std::string path = pathFor(slot);
    // 每次保存使用独立的临时文件，写入并关闭成功后才在同一目录替换旧档。
    static std::atomic<unsigned long> serial{0};
    const std::string tmp = path + "." +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
        "." + std::to_string(serial++) + ".tmp";
    try {
        // F17.02  先将完整数据写入临时文件，再更名到目标位置。发生异常时尝试清理临时文件并返回原因。
        ju::saveFile(tmp, data);
        fs::rename(tmp, path);
        return true;
    } catch (const std::exception& e) {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        if (err) *err = e.what();
        return false;
    }
}

Json SaveManager::load(int slot, std::string* err) {
    const std::string path = pathFor(slot);
    try {
        Json j = ju::loadFile(path);
        if (!j.is_object()) throw std::runtime_error("存档格式不是对象");
        int version = ju::getOr(j, "version", 0);
        if (version <= 0) throw std::runtime_error("存档缺少版本号（可能是坏档）");
        if (version > 1) throw std::runtime_error("存档版本过新（" + std::to_string(version) + "），无法读取");
        return j;
    } catch (const std::exception& e) {
        if (err) *err = e.what();
        return Json{};
    }
}

// R7：删除槽位存档；文件本就不存在视为成功
bool SaveManager::remove(int slot, std::string* err) {
    const std::string path = pathFor(slot);
    std::error_code ec;
    const bool existed = fs::exists(path, ec);
    if (!existed) return true;
    fs::remove(path, ec);
    if (ec) {
        if (err) *err = "删除存档失败: " + ec.message();
        return false;
    }
    return true;
}

std::vector<SaveManager::SlotInfo> SaveManager::listSlots(const ConfigManager* config) const {
    std::vector<SlotInfo> out;
    for (int slot = kAutoSlot; slot <= kManualSlots; ++slot) {
        auto& info = out.emplace_back();
        info.slot = slot;
        std::error_code ec;
        info.exists = fs::exists(pathFor(slot), ec);
        if (!info.exists) continue;
        try {
            const Json j = ju::loadFile(pathFor(slot));
            info.version = ju::getOr(j, "version", 0);
            if (info.version != 1) {
                info.summary = info.version > 1 ? "版本过新，无法读取" : "存档损坏，无法读取";
                continue;
            }
            if (config) validateGame(j, *config);
            const Json meta = j.value("meta", Json::object());
            const int money = ju::getOr(meta, "money", 0);
            std::string loc = ju::getOr<std::string>(meta, "location", "宿舍");
            if (config) {
                TimeSystem time(*config);
                time.fromJson(j.at("time"));
                if (const auto* location = config->location(loc)) loc = location->name;
                info.summary = time.isSemesterOver() || ju::getOr(meta, "completed", false)
                    ? "学期已结束"
                    : "第" + std::to_string(time.week()) + "周 " + time.dayName() + " " + time.clockText();
            } else {
                info.summary = "第" + std::to_string(ju::getOr(meta, "week", 0)) + "周";
            }
            info.summary += " · ¥" + std::to_string(money) + " · " + loc;
            const int skill = ju::getOr(meta, "skill", -1);
            if (skill >= 0) info.summary += " · 股力" + std::to_string(skill);
        } catch (const std::exception&) {
            info.summary = "存档损坏，无法读取";
        }
    }
    return out;
}
