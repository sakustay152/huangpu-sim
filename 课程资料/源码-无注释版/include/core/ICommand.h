#pragma once
#include <string>
#include <utility>

class GameContext;

struct ActionResult {
    bool ok = false;
    bool consumedTime = false;
    std::string msg;
    std::string socialNpc;

    static ActionResult rejected(std::string reason) {
        return {false, false, std::move(reason), {}};
    }

    static ActionResult instant(std::string message) {
        return {true, false, std::move(message), {}};
    }

    static ActionResult timed(std::string message, std::string npc = {}) {
        return {true, true, std::move(message), std::move(npc)};
    }
};

class ICommand {
public:
    virtual ~ICommand() = default;

    virtual std::string name() const = 0;

    virtual ActionResult execute(GameContext& ctx) const = 0;
};
