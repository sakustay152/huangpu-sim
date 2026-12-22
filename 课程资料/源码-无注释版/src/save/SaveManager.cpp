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
}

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
    const Json previous = rng.toJson();
    try {
        validateGame(data, config);
        auto candidate = std::make_unique<GameContext>(config, rng, bus);
        candidate->loadFromJson(data);
        rng.fromJson(data.contains("rng") ? data["rng"] : previous);
        return candidate;
    } catch (const std::exception& e) {
        rng.fromJson(previous);
        err = e.what();
        return nullptr;
    }
}

std::string SaveManager::pathFor(int slot) const {
    return dir_ + "/slot" + std::to_string(slot) + ".json";
}

void SaveManager::ensureDir() const {
    std::error_code ec;
    fs::create_directories(dir_, ec);
}

bool SaveManager::save(int slot, const Json& data, std::string* err) {
    ensureDir();
    const std::string path = pathFor(slot);
    static std::atomic<unsigned long> serial{0};
    const std::string tmp = path + "." +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
        "." + std::to_string(serial++) + ".tmp";
    try {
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
