#pragma once

#include "commmon.h"
#include "database/module_ref.h"
#include <algorithm>
#include <functional>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>

namespace gordian {

struct SlicingTreeNode {};
struct SlicingTree {};

// DEBUG ONLY: region identity for the tracer (src/tracer). The solver never
// reads these values. IDs are plain integers, not pointers, so discarded parent
// regions cannot dangle; the history lives in the trace file, not in memory.
struct RegionDebugInfo {
  static constexpr std::size_t no_parent =
      std::numeric_limits<std::size_t>::max();
  std::size_t id = 0; // root is 0; the tracer assigns child IDs
  std::size_t parent_id = no_parent;
  std::size_t depth = 0;
};

#ifdef GORDIAN_MACRO_AWARE
// Axis-aligned footprint of a fixed instance (e.g. a macro), in DBU.
struct Obstacle {
  double x_min, y_min, x_max, y_max;
};
#endif

struct Region {
  // we only need to partition moavble modules, fixed modules are NOT used to
  // build constraint system
  Vector<const database::ModuleRef *> movable_modules;

  double x_min, y_min, x_max, y_max;

#ifdef GORDIAN_MACRO_AWARE
  // Fixed footprints clipped to this region, assumed not to overlap each other.
  Vector<Obstacle> obstacles{};
#endif

  RegionDebugInfo
      debug{}; // DEBUG ONLY; keep last so aggregate init is unchanged
  // The dependent (eliminated) module of this region's centre-of-gravity
  // constraint. Choosing the largest area S_k keeps every entry -S_m/S_k of Z
  // in [-1, 0) and the representative's x0 entry (D_r/S_k) * centre as small as
  // possible, which bounds the conditioning of Z^T C Z. Ties go to the smallest
  // module ID, so the choice is deterministic and independent of member order.
  // Stateless (no cache) so Region stays an aggregate; the builder calls this
  // twice per region and both calls must agree, which determinism guarantees.
  auto representative() const -> const database::ModuleRef * {
    if (movable_modules.empty()) {
      throw std::logic_error("Region::representative: region has no modules");
    }
    // const auto larger = [](const ModuleRef *a, const ModuleRef *b) {
    //   const double area_a = a->get_area();
    //   const double area_b = b->get_area();
    //   return area_a != area_b ? area_a > area_b : a->get_id() < b->get_id();
    // };
    // return *std::ranges::min_element(movable_modules, larger);
    return movable_modules.front();
  }
#ifdef GORDIAN_MACRO_AWARE
  auto get_area() const -> double {
    return (x_max - x_min) * (y_max - y_min);
  }
  // Area left for movable modules once the obstacles are taken out.
  auto get_free_area() const -> double {
    double free = get_area();
    for (const auto &o : obstacles) {
      free -= (o.x_max - o.x_min) * (o.y_max - o.y_min);
    }
    return std::max(0.0, free);
  }
  // An almost fully covered region falls back to plain rectangle geometry.
  auto has_free_area() const -> bool {
    return get_free_area() > 1e-9 * get_area();
  }
  // Target of the centre-of-gravity constraint: the centroid of the free area.
  auto get_centre_xy() const -> Pair<double> {
    const double x_mid = 0.5 * x_min + 0.5 * x_max;
    const double y_mid = 0.5 * y_min + 0.5 * y_max;
    if (obstacles.empty() || !has_free_area()) {
      return {x_mid, y_mid};
    }
    // Moments are taken about the rectangle centre to limit cancellation.
    double mx = 0, my = 0;
    for (const auto &o : obstacles) {
      const double area = (o.x_max - o.x_min) * (o.y_max - o.y_min);
      mx -= area * (0.5 * o.x_min + 0.5 * o.x_max - x_mid);
      my -= area * (0.5 * o.y_min + 0.5 * o.y_max - y_mid);
    }
    const double free = get_free_area();
    return {std::clamp(x_mid + mx / free, x_min, x_max),
            std::clamp(y_mid + my / free, y_min, y_max)};
  }
  // Keep the parts of the given footprints that lie inside this region.
  void clip_obstacles_from(const Vector<Obstacle> &source) {
    obstacles.clear();
    for (const auto &o : source) {
      const Obstacle c{std::max(o.x_min, x_min), std::max(o.y_min, y_min),
                       std::min(o.x_max, x_max), std::min(o.y_max, y_max)};
      if (c.x_min < c.x_max && c.y_min < c.y_max) {
        obstacles.push_back(c);
      }
    }
  }
#else
  auto get_centre_xy() const -> Pair<double> {
    return {0.5 * x_min + 0.5 * x_max, 0.5 * y_min + 0.5 * y_max};
  }
#endif
};

enum class RegionPartitionPolicy { Naive };

template <RegionPartitionPolicy Policy> struct RegionPartitioner;

template <> struct RegionPartitioner<RegionPartitionPolicy::Naive> {
  RegionPartitioner(const Region &region, bool is_vertical)
      : p_region__(region),
        p_movable_modules_sorted__(region.movable_modules.begin(),
                                   region.movable_modules.end()),
        area_prefix__(region.movable_modules.size()),
        is_vertical__(is_vertical), p_x_min__(region.x_min),
        p_x_max__(region.x_max), p_y_min__(region.y_min),
        p_y_max__(region.y_max) {
    auto coord = [is_vertical](const database::ModuleRef *m) -> double {
      const auto [x, y] = m->get_xy();
      return is_vertical ? x : y;
    };
    std::ranges::sort(p_movable_modules_sorted__, {}, coord);
  }

  void skip_when_n_modules_below(const size_t n_modules) {
    skip_partition_when_n_modules_below__ = n_modules;
  }

  auto partition() -> std::optional<std::pair<Region, Region>> {
    if (p_movable_modules_sorted__.size() <=
        skip_partition_when_n_modules_below__) {
      return std::nullopt;
    }
    const auto split = naive_find_split__();
    if (!split) {
      return std::nullopt;
    }
    return partition__(split->first, split->second);
  }

private:
  auto partition__(const size_t &module_split_idx,
                   const double region_split_coord)
      -> std::pair<Region, Region> {
    const auto &is_vertical = is_vertical__;
    const auto &sorted_movables = p_movable_modules_sorted__;
    Vector<const database::ModuleRef *> left_modules(
        sorted_movables.begin(), sorted_movables.begin() + module_split_idx);
    Vector<const database::ModuleRef *> right_modules(
        sorted_movables.begin() + module_split_idx, sorted_movables.end());
    Region left_region{left_modules, p_x_min__, p_y_min__,
                       is_vertical ? region_split_coord : p_x_max__,
                       is_vertical ? p_y_max__ : region_split_coord};
    Region right_region{
        right_modules, is_vertical ? region_split_coord : p_x_min__,
        is_vertical ? p_y_min__ : region_split_coord, p_x_max__, p_y_max__};
#ifdef GORDIAN_MACRO_AWARE
    left_region.clip_obstacles_from(p_region__.obstacles);
    right_region.clip_obstacles_from(p_region__.obstacles);
#endif
    return std::make_pair(left_region, right_region);
  }
  auto naive_find_split__() -> std::optional<std::pair<size_t, double>> {
    auto &sorted = p_movable_modules_sorted__;
    auto &area_prefix = area_prefix__;

    if (sorted.size() < 3) {
      return std::nullopt;
    }

    std::transform_inclusive_scan(
        sorted.begin(), sorted.end(), area_prefix.begin(), std::plus<>(),
        [](const database::ModuleRef *m) { return m->get_area(); });

    const double total_area = area_prefix.back();
    if (total_area == 0.0) {
      return std::nullopt;
    }

    const auto candidates =
        std::span(area_prefix).first(area_prefix.size() - 1);

    const auto best_left_it = std::ranges::min_element(
        candidates, {}, [total_area](double area_prefix) {
          return std::abs(area_prefix - 0.5 * total_area);
        });

    // area_prefix[k] includes module k, so the left side holds k + 1 modules.
    // Candidates exclude the last prefix, so both sides are non-empty.
    const auto module_split_idx = static_cast<size_t>(
        std::ranges::distance(candidates.begin(), best_left_it) + 1);

    const auto &lo = is_vertical__ ? p_x_min__ : p_y_min__;
    const auto &hi = is_vertical__ ? p_x_max__ : p_y_max__;
    const auto alpha = *best_left_it / total_area;
#ifdef GORDIAN_MACRO_AWARE
    const auto region_split_coord = find_cut__(lo, hi, alpha);
#else
    const auto region_split_coord = lo + alpha * (hi - lo);
#endif

    return std::make_pair(module_split_idx, region_split_coord);
  }

#ifdef GORDIAN_MACRO_AWARE
  // Coordinate that leaves a fraction alpha of the region's free area on the
  // low side. Both children then get capacity in proportion to their movable
  // area, and their free-area centroids average to the parent's.
  auto find_cut__(const double lo, const double hi, const double alpha) const
      -> double {
    const auto &obstacles = p_region__.obstacles;
    if (obstacles.empty() || !p_region__.has_free_area()) {
      return lo + alpha * (hi - lo);
    }
    const double extent = is_vertical__ ? p_y_max__ - p_y_min__
                                        : p_x_max__ - p_x_min__;
    const auto free_below = [&](const double cut) {
      double free = (cut - lo) * extent;
      for (const auto &o : obstacles) {
        const double o_lo = is_vertical__ ? o.x_min : o.y_min;
        const double o_hi = is_vertical__ ? o.x_max : o.y_max;
        const double width = is_vertical__ ? o.y_max - o.y_min
                                           : o.x_max - o.x_min;
        free -= std::clamp(cut - o_lo, 0.0, o_hi - o_lo) * width;
      }
      return free;
    };
    // free_below never decreases with the cut, so bisection is safe.
    const double target = alpha * p_region__.get_free_area();
    double a = lo, b = hi;
    for (int i = 0; i < 60; ++i) {
      const double mid = 0.5 * a + 0.5 * b;
      (free_below(mid) < target ? a : b) = mid;
    }
    return 0.5 * a + 0.5 * b;
  }
#endif

private:
  const Region &p_region__;
  Vector<const database::ModuleRef *> p_movable_modules_sorted__;
  Vector<double> area_prefix__;
  bool is_vertical__;
  double p_x_min__, p_x_max__, p_y_min__, p_y_max__;
  double skip_partition_when_n_modules_below__ = 3;
};

} // namespace gordian
