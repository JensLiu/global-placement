#pragma once

#include "database/module_registry.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

namespace rbsm {

struct NetBatch {
  std::vector<database::NetId> nets;
  std::vector<bool> active; // Union of movable owners, indexed by ModuleId.
};

// Algorithm 1: the degree counts distinct neighbouring nets, not shared pins.
inline auto net_degrees(const database::ModuleRegistry &registry)
    -> std::vector<std::size_t> {
  using database::NetId;
  std::vector<std::vector<NetId>> incident(registry.size());
  for (const auto &net : registry.nets()) {
    for (auto id : net.modules()) {
      incident[id].push_back(net.id());
    }
  }

  const auto n = registry.nets().size();
  std::vector<std::size_t> degrees(n);
  std::vector<NetId> seen(n, n);
  for (const auto &net : registry.nets()) {
    for (auto id : net.modules()) {
      for (auto other : incident[id]) {
        if (other != net.id() && seen[other] != net.id()) {
          seen[other] = net.id();
          ++degrees[net.id()];
        }
      }
    }
  }
  return degrees;
}

class NetSampler {
public:
  explicit NetSampler(const database::ModuleRegistry &registry,
                      double temperature = 1.0)
      : registry__(registry) {
    if (!(temperature > 0) || !std::isfinite(temperature)) {
      throw std::invalid_argument("Sampling temperature must be finite and positive");
    }
    const auto degrees = net_degrees(registry);
    for (auto degree : degrees) {
      logits__.push_back(static_cast<double>(degree) / temperature);
    }
  }

  auto draw(std::mt19937 &rng) const -> NetBatch {
    // Gumbel top-k samples Eq. (17) without replacement. Work in log space
    // so large degrees do not overflow exp(degree / temperature).
    const auto n = logits__.size();
    const auto count = (n + 4) / 5;
    std::vector<std::pair<double, database::NetId>> keys;
    keys.reserve(n);
    std::extreme_value_distribution<double> gumbel;
    for (database::NetId id = 0; id < n; ++id) {
      keys.emplace_back(logits__[id] + gumbel(rng), id);
    }
    if (count < n) {
      std::nth_element(keys.begin(), keys.begin() + count, keys.end(),
                       std::greater<>{});
    }
    NetBatch batch;
    batch.active.resize(registry__.movable_count());
    batch.nets.reserve(count);
    for (std::size_t k = 0; k < count; ++k) {
      const auto id = keys[k].second;
      batch.nets.push_back(id);
      for (auto owner : registry__.net(id).modules()) {
        if (registry__.is_movable(owner)) {
          batch.active[owner] = true;
        }
      }
    }
    return batch;
  }

private:
  const database::ModuleRegistry &registry__;
  std::vector<double> logits__;
};

} // namespace rbsm
