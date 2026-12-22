#include "economy/Location.h"

namespace { const std::string kEmpty; }

const std::string& Location::id() const noexcept { return definition_ ? definition_->id : kEmpty; }
const std::string& Location::name() const noexcept { return definition_ ? definition_->name : kEmpty; }
const std::string& Location::description() const noexcept { return definition_ ? definition_->desc : kEmpty; }
int Location::defaultFare() const noexcept { return definition_ ? definition_->fare : 0; }
const std::string& Location::residentNpcId() const noexcept { return definition_ ? definition_->npcId : kEmpty; }
