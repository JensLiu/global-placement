#pragma once

#include "database/pin_ref.h"
#include <span>
#include <vector>

namespace database {

using NetId = std::size_t;

class NetRef {
public:
  auto id() const -> NetId { return id__; }
  auto weight() const -> double { return weight__; }
  auto pin_count() const -> std::size_t { return pins__.size(); }
  auto pins() const -> std::span<const PinRef> { return pins__; }
  auto pins(ModuleId owner) const -> std::span<const PinRef>;
  auto modules() const -> std::span<const ModuleId> { return modules__; }

private:
  friend class ModuleRegistry;
  NetRef(NetId id, double weight, std::vector<PinRef> pins);
  NetId id__;
  double weight__;
  std::vector<PinRef> pins__;
  std::vector<ModuleId> modules__; // One ID per distinct pin owner.
};

} // namespace database
