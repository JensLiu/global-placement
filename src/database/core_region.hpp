#pragma once

#include "database/module_registry.hpp"
#include "database/region.hpp"
#include <odb/db.h>
namespace database {

inline auto make_core_region(odb::dbBlock *block,
                             const ModuleRegistry &registry) -> Region {
  Region region;
  for (const auto &module : registry.get_movable_modules()) {
    region.movable_modules.push_back(&module);
  }
  const auto core_area = block->getCoreArea();
  region.x_min = core_area.xMin();
  region.y_min = core_area.yMin();
  region.x_max = core_area.xMax();
  region.y_max = core_area.yMax();
#ifdef GORDIAN_MACRO_AWARE
  // Macros and other fixed instances occupy space cells cannot use.
  Vector<Obstacle> fixed_footprints;
  for (auto *inst : block->getInsts()) {
    const auto id = registry.from_inst(inst)->get_id();
    if (registry.is_fixed(id)) {
      const auto box = inst->getBBox()->getBox();
      fixed_footprints.push_back(
          {static_cast<double>(box.xMin()), static_cast<double>(box.yMin()),
           static_cast<double>(box.xMax()), static_cast<double>(box.yMax())});
    }
  }
  region.clip_obstacles_from(fixed_footprints);
#endif
  return region;
}
} // namespace database
