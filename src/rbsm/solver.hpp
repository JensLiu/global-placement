#pragma once

#include "database/module_ref.h"
#include "database/module_registry.h"
#include "rbsm/net_sampler.hpp"
#include "rbsm/spatial_index.hpp"
#include "tracer/placement_tracer.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <functional>
#include <map>
#include <numbers>
#include <optional>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

// Equations (15)–(16), p. 872: signed ratios for both penalties.
// This switch concerns the weights only, not the stochastic extensions.
#define RBSM_PAPER

namespace rbsm {
using namespace database;

class Solver {
public:
  explicit Solver(ModuleRegistry &registry, double mean_field_alpha = 5.0)
      : registry__(registry), spatial_index__(registry),
        mean_field_alpha__(mean_field_alpha) {
    if (!std::isfinite(mean_field_alpha) || mean_field_alpha < 0) {
      throw std::invalid_argument(
          "Mean-field coefficient must be finite and nonnegative");
    }
  }

  struct PassResult {
    double val = 0;
    std::vector<double> dx, dy; // Movable IDs only, including zero derivatives.
  };

  auto hpwl_subpass(const NetBatch *batch = nullptr) const -> PassResult {
    std::vector<double> dx, dy;
    dx.resize(registry__.movable_count());
    dy.resize(registry__.movable_count());
    double output = 0;

    const auto count = batch ? batch->nets.size() : registry__.nets().size();
    for (size_t k = 0; k < count; ++k) {
      const auto &net = registry__.net(batch ? batch->nets[k] : k);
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
    // The paper does not define division by a zero component. Omit that
    // direction rather than letting an artificial zero mask a negative ratio.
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

  auto boundary_subpass(const std::vector<double> &gamma,
                        const NetBatch *batch = nullptr) const -> PassResult {
    PassResult result;
    result.dx.resize(registry__.movable_count());
    result.dy.resize(registry__.movable_count());
    for (const auto &module : registry__.movable_modules()) {
      const auto id = module.get_id();
      if (batch && !batch->active[id]) continue;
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

  auto overlap_subpass(const OverlapGamma &gamma,
                       const NetBatch *batch = nullptr,
                       double fallback = gamma_0) -> PassResult {
    // Only batch members interact, but fixed obstacles are always present.
    spatial_index__.build(batch ? &batch->active : nullptr);
    PassResult result;
    result.dx.resize(registry__.movable_count());
    result.dy.resize(registry__.movable_count());
    for (const auto &mi : registry__.movable_modules()) {
      const auto i = mi.get_id();
      if (batch && !batch->active[i]) continue;
      for (const auto j : spatial_index__.overlaps(i)) {
        if (j <= i) {
          continue;
        }
        const auto diff = overlap_diff(mi, *registry__.at(j));
        const auto it = gamma.find({i, j});
        const double weight = it == gamma.end() ? fallback : it->second;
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

  // Section 3.1.3: the mean is over all physical blocks, not the sampled
  // owners or the die centre. Only active coordinates are optimisation variables.
  void add_mean_field(PassResult &wire, const NetBatch *batch = nullptr) const {
    double mx = 0, my = 0;
    size_t count = 0;
    for (const auto &module : registry__.modules()) {
      if (module.is_virtual()) continue;
      mx += module.get_x();
      my += module.get_y();
      ++count;
    }
    if (count == 0) return;
    mx /= count;
    my /= count;
    for (const auto &module : registry__.modules()) {
      if (module.is_virtual()) continue;
      const auto i = module.get_id();
      const double x = module.get_x() - mx, y = module.get_y() - my;
      wire.val += mean_field_alpha__ * (x * x + y * y);
      if (registry__.is_movable(i) && (!batch || batch->active[i])) {
        // The derivative through the mean cancels since deviations sum to zero.
        wire.dx[i] += 2 * mean_field_alpha__ * x;
        wire.dy[i] += 2 * mean_field_alpha__ * y;
      }
    }
  }

  // Algorithm 2: one norm over the entire active gradient, fresh noise
  // for each half-step. k is the one-based global inner step.
  static void perturb(PassResult &pass, const NetBatch &batch, size_t k,
                      std::mt19937 &rng) {
    assert(k > 0);
    double squared_norm = 0;
    for (size_t i = 0; i < batch.active.size(); ++i) {
      if (!batch.active[i]) continue;
      squared_norm += pass.dx[i] * pass.dx[i] + pass.dy[i] * pass.dy[i];
    }
    const double step = static_cast<double>(k);
    const double scale = 0.2 * std::sqrt(squared_norm) / (step * step * step);
    if (scale == 0) return;
    std::normal_distribution<double> noise;
    for (size_t i = 0; i < batch.active.size(); ++i) {
      if (!batch.active[i]) continue;
      pass.dx[i] += scale * noise(rng);
      pass.dy[i] += scale * noise(rng);
    }
  }

  void update_positions(const PassResult &pass, const double learning_rate,
                        const NetBatch *batch = nullptr) {
    for (const auto &module : registry__.movable_modules()) {
      const auto id = module.get_id();
      if (batch && !batch->active[id]) continue;
      const auto [x, y] = module.get_xy();
      registry__.place_module(id, x - learning_rate * pass.dx[id],
                              y - learning_rate * pass.dy[id]);
    }
  }

  void pass(double learning_rate, const std::optional<NetSampler> &sampler,
            std::mt19937 &rng, std::mt19937 &noise_rng, size_t outer,
            const PassResult &full_hpwl) {
    // Equations (15)–(16) use pure HPWL, without regularisation or noise.
    const auto gamma_i = boundary_gamma(full_hpwl);
    const auto gamma_ij = overlap_gamma(full_hpwl);
    for (size_t step = 0; step < n_steps; step++) {
      NetBatch sampled;
      if (sampler) sampled = sampler->draw(rng);
      const auto *batch = sampler ? &sampled : nullptr;
      const auto k = outer * n_steps + step + 1;
      auto wire = !batch && step == 0 ? full_hpwl : hpwl_subpass(batch);
      add_mean_field(wire, batch);
      if (batch) perturb(wire, *batch, k, noise_rng);
      update_positions(wire, learning_rate, batch);

      auto penalties = boundary_subpass(gamma_i, batch);
      const auto overlap = overlap_subpass(gamma_ij, batch);
      penalties.val += overlap.val;
      for (size_t i = 0; i < registry__.movable_count(); i++) {
        penalties.dx[i] += overlap.dx[i];
        penalties.dy[i] += overlap.dy[i];
      }
      if (batch) perturb(penalties, *batch, k, noise_rng);
      update_positions(penalties, learning_rate, batch);
    }
  }

  void random_initialise(unsigned seed = 67) {
    std::mt19937 rng(seed);
    for (const auto &module : registry__.movable_modules()) {
      const auto [xmin, ymin, xmax, ymax] = centre_bounds(module);
      const double x = std::uniform_real_distribution<double>(xmin, xmax)(rng);
      const double y = std::uniform_real_distribution<double>(ymin, ymax)(rng);
      registry__.place_module(module.get_id(), x, y);
    }
  }

  auto converged(double previous_hpwl, double current_hpwl) -> bool {
    // Algorithm 3 uses the new wirelength as the denominator.
    const bool stable = current_hpwl == 0
                            ? previous_hpwl == 0
                            : std::abs(previous_hpwl / current_hpwl - 1) < 1e-4;
    if (!stable) return false;

    // Full placement, not the last batch. Count each intersection once.
    double total = 0, overlap = 0;
    for (const auto &module : registry__.modules()) {
      if (!module.is_virtual()) total += module.get_area();
    }
    if (total == 0) return true;
    spatial_index__.build();
    for (const auto &mi : registry__.movable_modules()) {
      const auto i = mi.get_id();
      const auto a = mi.get_bbox().value();
      for (auto j : spatial_index__.overlaps(i)) {
        if (j > i) {
          overlap += intersection_area(a, registry__.at(j)->get_bbox().value());
          if (overlap >= 0.02 * total) return false;
        }
      }
    }
    return true;
  }

  enum class Mode { FullBatch, Stochastic };

  void run(double temperature = 1.0, Mode mode = Mode::FullBatch) {
    // FullBatch keeps the mean field but disables both sampling and noise.
    std::optional<NetSampler> sampler;
    if (mode == Mode::Stochastic) sampler.emplace(registry__, temperature);
    std::mt19937 rng(68), noise_rng(69);
    random_initialise();
    gordian::tracer::Tracer trace;
    trace.sample_rbsm(registry__, 0, "input");
    auto hpwl = hpwl_subpass();
    double lr = learning_rate_0;
    std::vector<std::pair<double, double>> previous(registry__.movable_count());
    for (size_t i = 0; i < max_iters; i++) {
      for (const auto &module : registry__.movable_modules()) {
        previous[module.get_id()] = module.get_xy();
      }
      pass(lr, sampler, rng, noise_rng, i, hpwl);
      auto next = hpwl_subpass();
      if (converged(hpwl.val, next.val)) {
        // Algorithm 3, line 20 returns z_k, not the trial z_{k+1}.
        for (size_t id = 0; id < previous.size(); ++id) {
          registry__.place_module(id, previous[id].first, previous[id].second);
        }
        break;
      }
      hpwl = std::move(next);
      lr = learning_rate_0 * (1 + std::cos(std::numbers::pi * i / max_iters)) / 2;
      trace.sample_rbsm(registry__, i + 1, "outer");
    }
  }

private:
  ModuleRegistry &registry__;
  SpatialIndex spatial_index__;
  const double mean_field_alpha__;
  static constexpr double gamma_0 = 1000;
  const size_t n_steps = 25;
  const double learning_rate_0 = 0.1;
  const size_t max_iters = 1000;
};

} // namespace rbsm
