#pragma once

#include "database/module_ref.h"

namespace database {

// Pin offsets are measured once, before the first placement update. The
// registry finishes building its module vector before any pin borrows it.
class PinRef {
public:
  auto get_module() const -> const ModuleRef & { return *module__; }
  auto get_offset() const -> std::pair<double, double> { return offset__; }
  auto get_xy() const -> std::pair<double, double> {
    const auto [x, y] = module__->get_xy();
    return {x + offset__.first, y + offset__.second};
  }

private:
  friend class ModuleRegistry;
  PinRef(const ModuleRef &owner, double dx, double dy)
      : module__(&owner), offset__(dx, dy) {}

  const ModuleRef *module__;
  std::pair<double, double> offset__;
};

} // namespace database
