#include "database/odb_access.h"
#include "odb/db.h"
#include "rbsm/spatial_index.hpp"
#include "tracer/placement_tracer.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace gordian::tracer {

void Tracer::sample_rbsm(const database::ModuleRegistry &registry,
                         std::size_t step, const char *stage) noexcept {
  if (!active())
    return;
  try {
    auto *block = database::OpenDbAccess::block(registry);
    const double dbu = block->getDbUnitsPerMicron();
    if (dbu <= 0)
      throw std::runtime_error("invalid trace DBU scale");
    const auto core = registry.core();
    IterationSnapshot snapshot;
    snapshot.iteration = solves_;
    snapshot.regions.push_back(
        {0, std::nullopt, 0, {core.xmin, core.ymin, core.xmax, core.ymax}});
    snapshot.modules.reserve(registry.movable_count());
    auto &stats = snapshot.rbsm.emplace(RbsmFrame{step, stage});
    for (const auto &module : registry.movable_modules()) {
      const auto [x, y] = module.get_xy();
      if (!std::isfinite(x) || !std::isfinite(y))
        throw std::runtime_error("nonfinite RBSM position");
      snapshot.modules.push_back({module.get_id(), 0, x, y});
    }

    // Re-evaluate the *current* placement: the solver's pass values belong
    // to the positions before its update. The usual tracer HPWL uses pins.
    for (const auto &net : registry.nets()) {
      const auto ids = net.modules();
      if (ids.size() < 2)
        continue;
      auto [xmin, ymin] = registry.at(ids.front())->get_xy();
      auto xmax = xmin, ymax = ymin;
      for (auto id : ids) {
        const auto [x, y] = registry.at(id)->get_xy();
        xmin = std::min(xmin, x);
        xmax = std::max(xmax, x);
        ymin = std::min(ymin, y);
        ymax = std::max(ymax, y);
      }
      stats.centre_hpwl_um += (xmax - xmin) + (ymax - ymin);
    }
    stats.centre_hpwl_um /= dbu;

    // Independent index: never mutate the solver's search state. Count each
    // positive-area physical pair once, including movable/fixed pairs.
    rbsm::SpatialIndex index(registry);
    index.build();
    for (const auto &module : registry.movable_modules()) {
      const auto a = module.get_bbox().value();
      if (a.xmin < core.xmin || a.ymin < core.ymin || a.xmax > core.xmax ||
          a.ymax > core.ymax)
        ++stats.outside_core;
      const auto i = module.get_id();
      for (auto j : index.overlaps(i)) {
        if (j <= i)
          continue;
        const auto b = registry.at(j)->get_bbox().value();
        const double w = std::min(a.xmax, b.xmax) - std::max(a.xmin, b.xmin);
        const double h = std::min(a.ymax, b.ymax) - std::max(a.ymin, b.ymin);
        if (w > 0 && h > 0) {
          ++stats.overlapping_pairs;
          stats.pair_area_um2 += w * h;
        }
      }
    }
    stats.pair_area_um2 /= dbu * dbu;
    emit(block, registry, std::move(snapshot));
    ++solves_;
  } catch (const std::exception &error) {
    disable(error.what());
  } catch (...) {
    disable("unknown RBSM tracing error");
  }
}

} // namespace gordian::tracer
