#pragma once
#include <set>
#include <string>

#include "core/ISaveable.h"

class StoryFlags : public ISaveable {
public:
    bool has(const std::string& flag) const { return flags_.count(flag) > 0; }
    void set(const std::string& flag) { flags_.insert(flag); }
    void erase(const std::string& flag) { flags_.erase(flag); }
    const std::set<std::string>& all() const { return flags_; }

    bool hasAnswered(const std::string& id) const { return has(answerKey(id)); }
    void markAnswered(const std::string& id) { set(answerKey(id)); }

    Json toJson() const override;
    void fromJson(const Json& j) override;

private:
    static std::string answerKey(const std::string& id) { return "evt_done_" + id; }
    std::set<std::string> flags_;
};
