#pragma once

#include "database/module_ref.h"
#include "database/module_registry.h"
#include "rbsm/spatial_index.hpp"
#include "tracer/placement_tracer.hpp"

#include <cassert>
#include <cmath>
#include <functional>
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

  auto get_core_wh() -> std::pair<double, double> {
    const auto core = registry__.core();
    const double W = core.xmax - core.xmin;
    const double H = core.ymax - core.ymin;
    return std::make_pair(W, H);
  }

  auto boundary_subpass(const std::vector<double> &dL_dx,
                        const std::vector<double> &dL_dy) -> PassResult {
    const auto [W, H] = get_core_wh();

    double result = 0;
    std::vector<double> dx, dy;
    dx.resize(registry__.movable_count());
    dy.resize(registry__.movable_count());

    for (const auto module : registry__.movable_modules()) {
      const auto id = module.get_id();
      const double w = module.get_width(), h = module.get_height();
      const double half_w = w / 2;
      const double half_h = h / 2;
      const double wp = W - half_w;
      const double hp = H - half_h;
      const auto [x, y] = module.get_xy();

      // forward
      const double lb = std::max(0.0, half_w - x) + std::max(0.0, x - wp) +
                        std::max(0.0, half_h - y) + std::max(0.0, y - hp);
      // backward
      const auto partial = [](const auto x, const auto half_w, const auto wp) {
        if (x < half_w) {
          return std::make_pair(-1.0, false);
        } else if (x == half_w) {
          // [-1, 0]
          return std::make_pair(-0.5, true);
        } else if (half_w < x && x < wp) {
          return std::make_pair(0.0, true);
        } else if (x == wp) {
          // [0, 1]
          return std::make_pair(0.5, true);
        } else {
          return std::make_pair(1.0, false);
        }
      };
      const auto [dlb_dx, dx_has_zero] = partial(x, half_w, wp);
      const auto [dlb_dy, dy_has_zero] = partial(y, half_h, hp);
      const double gamma = [&]() {
        if (dx_has_zero && dy_has_zero) {
          return gamma_0;
        } else {
#ifdef RSBM_PAPER
          const auto gx = dlb_dx == 0 ? 0.0 : dL_dx[id] / dlb_dx;
          const auto gy = dlb_dy == 0 ? 0.0 : dL_dy[id] / dlb_dy;
#else
          const auto gx = dlb_dx == 0 ? 0.0 : std::abs(dL_dx[id] / dlb_dx);
          const auto gy = dlb_dy == 0 ? 0.0 : std::abs(dL_dy[id] / dlb_dy);
#endif
          if (dlb_dx == 0) {
            return std::ceil(gy);
          }
          if (dlb_dy == 0) {
            return std::ceil(gx);
          }
          return std::ceil(std::max(gx, gy));
        }
      }();
      dx[id] = gamma * dlb_dx;
      dy[id] = gamma * dlb_dy;
      result += gamma * lb;
    }
    return {result, std::move(dx), std::move(dy)};
  }

  auto overlap_subpass(const std::vector<double> &dL_dx,
                       const std::vector<double> &dL_dy) -> PassResult {
    spatial_index__.build();

    double result = 0;
    std::vector<double> dx, dy;
    dx.resize(registry__.movable_count());
    dy.resize(registry__.movable_count());

    const auto modules = registry__.movable_modules();
    for (const auto mi : modules) {
      const auto i = mi.get_id();
      const auto [xi, yi] = mi.get_xy();
      const auto wi = mi.get_width();
      const auto hi = mi.get_height();
      for (const auto j : spatial_index__.overlaps(i)) {
        if (j <= i) {
          continue;
        }
        const auto mj = registry__.at(j);
        const auto [xj, yj] = mj->get_xy();
        const auto wj = mj->get_width();
        const auto hj = mj->get_height();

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

        const auto gamma = [&]() {
          const auto dp_has_zero =
              s_has_zero || (sigma_x_has_zero && sigma_y_has_zero);
          if (dp_has_zero) {
            return gamma_0;
          } else {
            // The paper's learning gamma could be negative, is this the correct
            // behaviour?
#ifdef RBSM_PAPER
            const auto gx = dp_dx == 0 ? 0.0 : dL_dx[i] / dp_dx;
            const auto gy = dp_dy == 0 ? 0.0 : dL_dy[i] / dp_dy;
#else
            const auto gx = dp_dx == 0 ? 0.0 : std::abs(dL_dx[i] / dp_dx);
            const auto gy = dp_dy == 0 ? 0.0 : std::abs(dL_dy[i] / dp_dy);
#endif
            if (dp_dx == 0) {
              return std::ceil(gy);
            }
            if (dp_dy == 0) {
              return std::ceil(gx);
            }
            return std::ceil(std::max(gx, gy));
          }
        }();

        result += gamma * p;
        dx[i] += gamma * dp_dx;
        dy[i] += gamma * dp_dy;
        if (registry__.is_movable(j)) {
          dx[j] -= gamma * dp_dx;
          dy[j] -= gamma * dp_dy;
        }
      }
    }

    return {result, std::move(dx), std::move(dy)};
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
    for (int step = 0; step < n_steps; step++) {
      const auto hpwl = hpwl_subpass();
      update_positions(hpwl, learning_rate);

      const auto penalties = [&]() {
        const auto boundary = boundary_subpass(hpwl.dx, hpwl.dy);
        const auto overlap = overlap_subpass(hpwl.dx, hpwl.dy);
        std::vector<double> dx = std::move(boundary.dx);
        std::vector<double> dy = std::move(boundary.dy);
        const size_t n_movables = registry__.movable_count();
        assert(n_movables == dx.size() && n_movables == dy.size());
        for (size_t i = 0; i < n_movables; i++) {
          dx[i] += overlap.dx[i];
          dy[i] += overlap.dy[i];
        }
        return PassResult{boundary.val + overlap.val, std::move(dx),
                          std::move(dy)};
      }();
      update_positions(penalties, learning_rate);
    }
  }

  void random_initialise() {
    std::mt19937 rng(67);
    const auto core = registry__.core();
    for (const auto &module : registry__.movable_modules()) {
      const double half_w = module.get_width() / 2;
      const double half_h = module.get_height() / 2;
      const double xmin = core.xmin + half_w, xmax = core.xmax - half_w;
      const double ymin = core.ymin + half_h, ymax = core.ymax - half_h;
      if (xmin > xmax || ymin > ymax) {
        throw std::runtime_error("Movable module does not fit inside the core");
      }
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
  const double n_steps = 25;
  const double learning_rate_0 = 1;
  const size_t max_iters = 1000;
};

} // namespace rbsm
