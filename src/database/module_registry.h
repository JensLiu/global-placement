#pragma once

#include "database/io_mode.h"
#include "database/net_ref.h"

#include <cstddef>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace odb {
class dbBlock;
class dbNet;
} // namespace odb

namespace database {

// Owns placement data, not OpenDB objects. Keep the source block alive for
// diagnostics and writeback. Placement updates preserve views; successful
// recollection invalidates all views, regions and spatial indices.
class ModuleRegistry {
public:
  ModuleRegistry() = default;
  ModuleRegistry(const ModuleRegistry &) = delete;
  auto operator=(const ModuleRegistry &) -> ModuleRegistry & = delete;

  // Commit a complete snapshot only after all endpoint and geometry checks.
  void collect(odb::dbBlock *block, IoMode io_mode);

  auto nets() const -> std::span<const NetRef> {
    require_collected__();
    return nets__;
  }
  auto net(NetId id) const -> const NetRef & {
    require_collected__();
    return nets__.at(id);
  }
  auto core() const -> ModuleBBox {
    require_collected__();
    return core__;
  }

  auto from_inst(odb::dbInst *inst) const -> const ModuleRef * {
    require_collected__();
    if (inst == nullptr) {
      throw std::invalid_argument("ModuleRegistry::from_inst: null instance");
    }
    return &modules__.at(inst_to_id__.at(inst));
  }

  auto from_bterm(odb::dbBTerm *bterm) const -> const ModuleRef * {
    require_collected__();
    if (bterm == nullptr) {
      throw std::invalid_argument("ModuleRegistry::from_bterm: null BTerm");
    }
    return &modules__.at(bterm_to_id__.at(bterm));
  }

  auto at(ModuleId id) const -> const ModuleRef * {
    require_collected__();
    return &modules__.at(id);
  }

  auto size() const -> std::size_t { return modules__.size(); }

  auto movable_count() const -> std::size_t { return fixed_module_id_start__; }
  auto fixed_count() const -> std::size_t { return size() - movable_count(); }

  // Read-only, non-owning views into the contiguous ID partitions. Successful
  // recollection, assignment, or destruction invalidates outstanding views.
  // Module IDs remain global registry IDs, not indices within these spans.
  auto movable_modules() const -> std::span<const ModuleRef> {
    return modules().first(fixed_module_id_start__);
  }

  auto fixed_modules() const -> std::span<const ModuleRef> {
    return modules().subspan(fixed_module_id_start__);
  }

  // Solver mobility is fixed at collection time, not read live from OpenDB.
  // IDs [0, movable_count()) are movable; all remaining registered IDs are
  // fixed.
  auto is_movable(ModuleId id) const -> bool {
    // Validate the ID rather than treating arbitrary IDs as fixed.
    (void)at(id);
    return id < fixed_module_id_start__;
  }

  auto is_fixed(ModuleId id) const -> bool { return !is_movable(id); }

  auto modules() const -> std::span<const ModuleRef> {
    require_collected__();
    return modules__;
  }

  void place_module(const ModuleId id, const double x, const double y) {
    if (is_fixed(id))
      throw std::invalid_argument("Cannot move a fixed module");
    modules__[id].xy__ = {x, y};
  }

private:
  friend class OpenDbAccess;
  void require_collected__() const {
    if (!collected__) {
      throw std::logic_error("ModuleRegistry: collect must be called first");
    }
  }

  void collect_nets__(IoMode io_mode);
  // Moving the module vector preserves the owner pointers held by net pins.
  auto operator=(ModuleRegistry &&) noexcept -> ModuleRegistry & = default;

  odb::dbBlock *block__ = nullptr;
  ModuleBBox core__{};
  std::vector<NetRef> nets__;
  std::vector<ModuleRef> modules__;
  std::unordered_map<odb::dbInst *, ModuleId> inst_to_id__;
  std::unordered_map<odb::dbBTerm *, ModuleId> bterm_to_id__;
  ModuleId fixed_module_id_start__ = 0;
  bool collected__ = false;
};

} // namespace database
