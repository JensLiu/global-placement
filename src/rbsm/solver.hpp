#pragma once

#include "database/module_ref.h"
#include "database/module_registry.h"
#include "rbsm/spatial_index.hpp"
#include "tracer/placement_tracer.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

namespace rbsm {
using namespace database;

class Solver {
public:
  explicit Solver(ModuleRegistry &registry)
      : registry__(registry), spatial_index__(registry) {}

  struct PassResult {
    double val = 0;
    std::vector<double> dx, dy; // Movable IDs only, including zero derivatives.
  };

  auto hpwl_subpass() const -> PassResult {
    std::vector<double> dx, dy;
    dx.resize(registry__.movable_count());
    dy.resize(registry__.movable_count());
    double output = 0;

    for (const auto &net : registry__.nets()) {
      if (net.modules().size() < 2) {
        continue;
      }
      const auto ids = net.modules();

      // collect extreme values
      const auto collect_extrema = [this, &ids](const auto accessor) {
        auto min = std::invoke(accessor, registry__.at(ids.front()));
        auto max = min;
        size_t n_mins = 0, n_maxes = 0;
        for (const auto id : ids) {
          const auto val = std::invoke(accessor, registry__.at(id));
          if (val < min) {
            min = val;
            n_mins = 0;
          }
          if (val > max) {
            max = val;
            n_maxes = 0;
          }
          n_mins += val == min;
          n_maxes += val == max;
        }
        return std::make_tuple(min, max, n_mins, n_maxes);
      };

      const auto [xmin, xmax, n_xmins, n_xmaxes] =
          collect_extrema(&ModuleRef::get_x);
      const auto [ymin, ymax, n_ymins, n_ymaxes] =
          collect_extrema(&ModuleRef::get_y);

      output += (xmax - xmin) + (ymax - ymin);

      // dx and dy are resized
      for (const auto id : ids) {
        if (!registry__.is_movable(id)) {
          continue;
        }
        const auto module = registry__.at(id);
        const auto [x, y] = module->get_xy();
        const auto dx_ =
            (x == xmax ? 1.0 / n_xmaxes : 0) - (x == xmin ? 1.0 / n_xmins : 0);
        const auto dy_ =
            (y == ymax ? 1.0 / n_ymaxes : 0) - (y == ymin ? 1.0 / n_ymins : 0);
        dx[id] += dx_;
        dy[id] += dy_;
      }
    }
    return {output, std::move(dx), std::move(dy)};
  }

private:
  struct PenaltyDiff {
    double val, dx, dy;
    bool has_zero; // The subdifferential contains the zero vector.
  };

  auto centre_bounds(const ModuleRef &module) const -> ModuleBBox {
    const auto core = registry__.core();
    const double half_w = module.get_width() / 2;
    const double half_h = module.get_height() / 2;
    const ModuleBBox bounds{core.xmin + half_w, core.ymin + half_h,
                            core.xmax - half_w, core.ymax - half_h};
    if (bounds.xmin > bounds.xmax || bounds.ymin > bounds.ymax) {
      throw std::runtime_error("Movable module does not fit inside the core");
    }
    return bounds;
  }

  auto boundary_diff(const ModuleRef &module) const -> PenaltyDiff {
    const auto [xmin, ymin, xmax, ymax] = centre_bounds(module);
    const auto [x, y] = module.get_xy();
    const double lb = std::max(0.0, xmin - x) + std::max(0.0, x - xmax) +
                      std::max(0.0, ymin - y) + std::max(0.0, y - ymax);
    const auto partial = [](double x, double lo, double hi) {
      if (x < lo)
        return -1.0;
      if (x > hi)
        return 1.0;
      // Midpoint at contact; the two slopes cancel for an exact fit.
      return (x == hi ? 0.5 : 0.0) - (x == lo ? 0.5 : 0.0);
    };
    return {lb, partial(x, xmin, xmax), partial(y, ymin, ymax), lb == 0};
  }

  auto overlap_diff(const ModuleRef &mi, const ModuleRef &mj) const
      -> PenaltyDiff {
    const auto [xi, yi] = mi.get_xy();
    const auto [xj, yj] = mj.get_xy();
    const auto wi = mi.get_width(), hi = mi.get_height();
    const auto wj = mj.get_width(), hj = mj.get_height();

    // forward
    const auto del_x = xi - xj;
    const auto del_y = yi - yj;
    const auto wij = (wi + wj) / 2;
    const auto hij = (hi + hj) / 2;
    const auto u = std::abs(del_x) / wij;
    const auto v = std::abs(del_y) / hij;
    const auto z = std::max(u, v);
    const auto q = 1 - z;
    const auto p = std::max(0.0, q);

    // backward
    const auto [s, s_has_zero] = [&]() {
      if (q > 0) {
        return std::make_pair(1.0, false);
      } else if (q == 0) {
        // [0, 1]
        return std::make_pair(0.5, true);
      } else {
        return std::make_pair(0.0, true);
      }
    }();

    // alpha can never result <0,0> in <dx, dy>
    // since dx requires alpha and dy requires (1-alpha).
    const auto alpha = [&]() {
      if (u > v) {
        return 1.0;
      } else if (u == v) {
        // [0, 1]
        return 0.5;
      } else {
        return 0.0;
      }
    }();

    const auto sigma = [&](const auto del) {
      if (del < 0) {
        return std::make_pair(-1.0, false);
      } else if (del == 0) {
        // [-1, 1]
        return std::make_pair(0.0, true);
      } else {
        return std::make_pair(1.0, false);
      }
    };
    const auto [sigma_x, sigma_x_has_zero] = sigma(del_x);
    const auto [sigma_y, sigma_y_has_zero] = sigma(del_y);

    const auto dp_dx = -s * alpha * sigma_x / wij;
    const auto dp_dy = -s * (1 - alpha) * sigma_y / hij;

    return {p, dp_dx, dp_dy,
            s_has_zero || (sigma_x_has_zero && sigma_y_has_zero)};
  }

  auto adaptive_gamma(double dL_dx, double dL_dy, const PenaltyDiff &diff) const
      -> double {
    if (diff.has_zero) {
      return gamma_0;
    }
    const auto ratio = [](double numerator, double denominator) {
#ifdef RBSM_PAPER
      return numerator / denominator;
#else
      return std::abs(numerator / denominator);
#endif
    };
    assert(diff.dx != 0 || diff.dy != 0);
    if (diff.dx == 0)
      return std::ceil(ratio(dL_dy, diff.dy));
    if (diff.dy == 0)
      return std::ceil(ratio(dL_dx, diff.dx));
    return std::ceil(std::max(ratio(dL_dx, diff.dx), ratio(dL_dy, diff.dy)));
  }

public:
  auto boundary_gamma(const PassResult &hpwl) const -> std::vector<double> {
    std::vector<double> gamma(registry__.movable_count());
    for (const auto &module : registry__.movable_modules()) {
      const auto id = module.get_id();
      gamma[id] =
          adaptive_gamma(hpwl.dx[id], hpwl.dy[id], boundary_diff(module));
    }
    return gamma;
  }

  auto boundary_subpass(const std::vector<double> &gamma) const -> PassResult {
    PassResult result;
    result.dx.resize(registry__.movable_count());
    result.dy.resize(registry__.movable_count());
    for (const auto &module : registry__.movable_modules()) {
      const auto id = module.get_id();
      const auto diff = boundary_diff(module);
      result.val += gamma[id] * diff.val;
      result.dx[id] = gamma[id] * diff.dx;
      result.dy[id] = gamma[id] * diff.dy;
    }
    return result;
  }

  using OverlapGamma = std::map<std::pair<ModuleId, ModuleId>, double>;

  auto overlap_gamma(const PassResult &hpwl) -> OverlapGamma {
    spatial_index__.build();
    OverlapGamma gamma;
    for (const auto &mi : registry__.movable_modules()) {
      const auto i = mi.get_id();
      for (const auto j : spatial_index__.overlaps(i)) {
        if (j <= i) {
          continue;
        }
        const auto diff = overlap_diff(mi, *registry__.at(j));
        const double weight = adaptive_gamma(hpwl.dx[i], hpwl.dy[i], diff);
        // Only the default is implicit. An explicit zero must survive movement.
        if (weight != gamma_0) {
          gamma.emplace(std::make_pair(i, j), weight);
        }
      }
    }
    return gamma;
  }

  auto overlap_subpass(const OverlapGamma &gamma) -> PassResult {
    // Update the neighbours, not their outer-iteration weights.
    spatial_index__.build();
    PassResult result;
    result.dx.resize(registry__.movable_count());
    result.dy.resize(registry__.movable_count());
    for (const auto &mi : registry__.movable_modules()) {
      const auto i = mi.get_id();
      for (const auto j : spatial_index__.overlaps(i)) {
        if (j <= i) {
          continue;
        }
        const auto diff = overlap_diff(mi, *registry__.at(j));
        const auto it = gamma.find({i, j});
        const double weight = it == gamma.end() ? gamma_0 : it->second;
        result.val += weight * diff.val;
        result.dx[i] += weight * diff.dx;
        result.dy[i] += weight * diff.dy;
        if (registry__.is_movable(j)) {
          result.dx[j] -= weight * diff.dx;
          result.dy[j] -= weight * diff.dy;
        }
      }
    }
    return result;
  }

  void update_positions(const PassResult &pass, const double learning_rate) {
    for (const auto &module : registry__.movable_modules()) {
      const auto id = module.get_id();
      const auto [x, y] = module.get_xy();
      registry__.place_module(id, x - learning_rate * pass.dx[id],
                              y - learning_rate * pass.dy[id]);
    }
  }

  void pass(const double learning_rate) {
    auto hpwl = hpwl_subpass();
    const auto gamma_i = boundary_gamma(hpwl);
    const auto gamma_ij = overlap_gamma(hpwl);
    for (size_t step = 0; step < n_steps; step++) {
      if (step != 0) {
        hpwl = hpwl_subpass();
      }
      update_positions(hpwl, learning_rate);

      auto penalties = boundary_subpass(gamma_i);
      const auto overlap = overlap_subpass(gamma_ij);
      penalties.val += overlap.val;
      for (size_t i = 0; i < registry__.movable_count(); i++) {
        penalties.dx[i] += overlap.dx[i];
        penalties.dy[i] += overlap.dy[i];
      }
      update_positions(penalties, learning_rate);
    }
  }

  void random_initialise() {
    std::mt19937 rng(67);
    for (const auto &module : registry__.movable_modules()) {
      const auto [xmin, ymin, xmax, ymax] = centre_bounds(module);
      const double x = std::uniform_real_distribution<double>(xmin, xmax)(rng);
      const double y = std::uniform_real_distribution<double>(ymin, ymax)(rng);
      registry__.place_module(module.get_id(), x, y);
    }
  }

  void run() {
    random_initialise();
    const double &lr0 = learning_rate_0;
    double lr = lr0;
    gordian::tracer::Tracer trace;
    for (size_t i = 0; i < max_iters; i++) {
      pass(lr);
      lr = lr0 * (1 + cos(std::numbers::pi * i / max_iters)) / 2;
      trace.sample_rbsm(registry__, i + 1, "outer");
    }
  }

private:
  ModuleRegistry &registry__;
  SpatialIndex spatial_index__;
  const double gamma_0 = 1000;
  const size_t n_steps = 25;
  const double learning_rate_0 = 0.1;
  const size_t max_iters = 1000;
};

} // namespace rbsm
