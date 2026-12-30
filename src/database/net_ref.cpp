#include "database/net_ref.h"

#include <algorithm>
#include <utility>

namespace database {
namespace {
auto owner_id(const PinRef &pin) -> ModuleId {
  return pin.get_module().get_id();
}
} // namespace

NetRef::NetRef(NetId id, double weight, std::vector<PinRef> pins)
    : id__(id), weight__(weight), pins__(std::move(pins)) {
  // Preserve terminal order within each module for GORDIAN's offset sums.
  std::ranges::stable_sort(pins__, {}, owner_id);
  modules__.reserve(pins__.size());
  for (const auto &pin : pins__) {
    const auto id = owner_id(pin);
    if (modules__.empty() || modules__.back() != id)
      modules__.push_back(id);
  }
}

auto NetRef::pins(ModuleId owner) const -> std::span<const PinRef> {
  return std::ranges::equal_range(pins__, owner, {}, owner_id);
}
} // namespace database
