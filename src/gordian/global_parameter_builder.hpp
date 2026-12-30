#pragma once

#include "commmon.h"
#include "database/module_registry.h"
#include "gordian/movable_system.hpp"

#include <cstdint>
#include <exception>
#include <mutex>
#include <tuple>

namespace gordian {

class GlobalParameterBuilder {
  // GORDIAN needs multiplicity and sums of offsets, not individual absolute
  // pin positions. Compute these once per incidence before visiting pairs.
  struct Term {
    database::ModuleId id;
    double count, dx, dy;
  };

  template <class Emit>
  static void for_each_term(const database::NetRef &net, Emit emit) {
    if (net.modules().size() < 2)
      return;
    const double scale = net.weight() / static_cast<double>(net.pin_count());
    Vector<Term> terms;
    terms.reserve(net.modules().size());
    for (const auto id : net.modules()) {
      const auto pins = net.pins(id);
      Term t{id, static_cast<double>(pins.size()), 0, 0};
      for (const auto &pin : pins) {
        const auto [dx, dy] = pin.get_offset();
        t.dx += dx;
        t.dy += dy;
      }
      terms.push_back(t);
    }

    for (const auto &a : terms) {
      for (const auto &b : terms) {
        if (a.id == b.id)
          continue;
        emit(a.id, b.id, scale * a.count * b.count,
             scale * (b.count * a.dx - a.count * b.dx),
             scale * (b.count * a.dy - a.count * b.dy));
      }
    }
  }

public:
  static auto build(const database::ModuleRegistry &registry) -> MovableSystem {
    const auto n = static_cast<Eigen::Index>(registry.size());
    MovableSystem full;
    full.C.resize(n, n);
    full.bx.setZero(n);
    full.by.setZero(n);
    for (const auto &net : registry.nets()) {
      for_each_term(net, [&](auto i, auto j, double w, double bx, double by) {
        full.C.coeffRef(i, j) -= w;
        full.C.coeffRef(i, i) += w;
        full.bx(i) += bx;
        full.by(i) += by;
      });
    }
    return build_movable_C_b__(std::move(full), registry);
  }

  static auto build_parallel(const database::ModuleRegistry &registry)
      -> MovableSystem {
    auto full = build_full_C_b_parallel__(registry);
    return build_movable_C_b__(std::move(full), registry);
  }

private:
  struct NetContribution__ {
    Vector<Eigen::Triplet<double>> C;
    Vector<std::tuple<Eigen::Index, double, double>> b;
  };

  static auto
  build_full_C_b_parallel__(const database::ModuleRegistry &registry)
      -> MovableSystem {
    const auto n_modules = static_cast<Eigen::Index>(registry.size());
    const auto nets = registry.nets();
    Vector<NetContribution__> contributions(nets.size());
    std::exception_ptr error;
    std::mutex error_mutex;
    const auto n_nets = static_cast<std::int64_t>(nets.size());

    // Read-only registry access; each iteration writes only its own slot.
#pragma omp parallel for schedule(dynamic, 64)
    for (std::int64_t k = 0; k < n_nets; ++k) {
      const auto slot = static_cast<std::size_t>(k);
      try {
        auto &out = contributions[slot];
        for_each_term(nets[slot],
                      [&](auto i, auto j, double w, double bx, double by) {
                        out.C.emplace_back(i, j, -w);
                        out.C.emplace_back(i, i, w);
                        out.b.emplace_back(i, bx, by);
                      });
      } catch (...) {
        // Exceptions must not leave an OpenMP region; rethrow afterwards.
        const std::lock_guard lock(error_mutex);
        if (!error) {
          error = std::current_exception();
        }
      }
    }
    if (error) {
      std::rethrow_exception(error);
    }

    // Serial merge in net order. setFromTriplets sums duplicates in insertion
    // order, matching the serial builder's coeffRef accumulation.
    std::size_t n_triplets = 0;
    for (const auto &contribution : contributions) {
      n_triplets += contribution.C.size();
    }
    Vector<Eigen::Triplet<double>> triplets;
    triplets.reserve(n_triplets);
    MovableSystem full;
    full.bx.setZero(n_modules);
    full.by.setZero(n_modules);
    for (auto &contribution : contributions) {
      triplets.insert(triplets.end(), contribution.C.begin(),
                      contribution.C.end());
      for (const auto &[i, bx, by] : contribution.b) {
        full.bx(i) += bx;
        full.by(i) += by;
      }
      contribution = {}; // release memory as we go
    }
    full.C.resize(n_modules, n_modules);
    full.C.setFromTriplets(triplets.begin(), triplets.end());
    return full;
  }

  static auto build_movable_C_b__(MovableSystem full,
                                  const database::ModuleRegistry &registry)
      -> MovableSystem {
    const auto m = static_cast<Eigen::Index>(registry.movable_count());
    const auto f = static_cast<Eigen::Index>(registry.fixed_count());
    if (f == 0) {
      return full;
    }

    MovableSystem result;
    result.C.resize(m, m);
    result.bx.setZero(m);
    result.by.setZero(m);
    if (m == 0) {
      return result;
    }

    Eigen::VectorXd xf(f), yf(f);
    Eigen::Index i = 0;
    for (const auto &module : registry.fixed_modules()) {
      const auto [x, y] = module.get_xy();
      xf(i) = x;
      yf(i) = y;
      ++i;
    }

    // C_MF has movable rows and fixed columns, not the bottom-left C_FM.
    const auto C_mf = full.C.topRightCorner(m, f);
    result.C = full.C.topLeftCorner(m, m);
    result.bx = full.bx.head(m) + C_mf * xf;
    result.by = full.by.head(m) + C_mf * yf;
    result.C.makeCompressed();
    return result;
  }
};
} // namespace gordian
