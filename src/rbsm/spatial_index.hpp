#pragma once

#include "database/module_ref.h"
#include "database/module_registry.h"
#include <vector>

#include <boost/geometry/geometry.hpp>
#include <boost/geometry/index/predicates.hpp>
#include <boost/geometry/index/rtree.hpp>

#include <ranges>
#include <span>

namespace rbsm {
using namespace database;
namespace bg = boost::geometry;
namespace bgi = boost::geometry::index;

class SpatialIndex {
  using Point = bg::model::point<double, 2, bg::cs::cartesian>;
  using BoostBox = bg::model::box<Point>;
  struct GetBox {
    using result_type = BoostBox;
    std::span<const ModuleRef> modules;

    auto operator()(ModuleId id) const -> BoostBox {
      const auto box = modules[id].get_bbox().value();
      return {Point{box.xmin, box.ymin}, Point{box.xmax, box.ymax}};
    }
  };

  using Tree = bgi::rtree<ModuleId, bgi::quadratic<16>, GetBox>;

public:
  SpatialIndex(const ModuleRegistry &registry) : registry__(registry) {}
  // The registry must outlive the tree. Rebuild after movement or recollection.
  void build() {
    const auto modules = registry__.modules();
    auto ids = modules | std::views::filter([](const auto &module) {
                 return module.get_bbox().has_value();
               }) |
               std::views::transform(
                   [](const auto &module) { return module.get_id(); });
    rtree__ =
        Tree(ids.begin(), ids.end(), bgi::quadratic<16>{}, GetBox{modules});
  }

  auto overlaps(const ModuleId id) -> std::vector<ModuleId> {
    // TODO: check valid ID
    const auto query_box = rtree__.indexable_get()(id);
    std::vector<ModuleId> candidates;
    rtree__.query(bgi::intersects(query_box), std::back_inserter(candidates));
    return candidates;
  }

private:
  const ModuleRegistry &registry__;
  Tree rtree__;
};

} // namespace rbsm
