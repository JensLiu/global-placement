#pragma once
#include "commmon.h"
#include "mincut/hypergraph.hpp"
#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>

namespace mincut {

inline auto gain(const Hypergraph &graph, const Vector<Side> &side,
                 std::size_t cell) -> int {

  const auto &nets = graph.nets_of(cell);
  int total = 0;
  for (const auto &net : nets) {
    int same = 0, other = 0;
    const auto &cells = graph.cells_of(net);
    for (const auto &c : cells) {
      if (side[c] == side[cell])
        same++;
      else
        other++;
    }
    if (same == 1 and other >= 1)
      total += 1;
    if (same >= 2 and other == 0)
      total -= 1;
  }
  return total;
}

// How much the cut drops if a and b, on the opposite siedes, trade places
inline auto swap_gain(const Hypergraph &graph, const Vector<Side> &side,
                      std::size_t a, std::size_t b) -> int {
  if (side[a] == side[b])
    throw std::invalid_argument("swap_gain: cells must be on opposite sides");
  int shared = 0;
  const auto &nets_of_a = graph.nets_of(a);
  for (const auto &net : nets_of_a) {
    const auto &cells = graph.cells_of(net);
    int a_side = 0, b_side = 0;
    if (!std::binary_search(cells.begin(), cells.end(), b))
      continue;
    for (const auto &cell : cells) {
      if (side[cell] == side[a]) {
        a_side++;
      }
      if (side[cell] == side[b]) {
        b_side++;
      }
    }
    if (a_side == 1)
      shared++;
    if (b_side == 1)
      shared++;
  }
  return gain(graph, side, a) + gain(graph, side, b) - shared;
}

struct Swap {
  std::size_t a; // left
  std::size_t b; // right
  int gain;
};

// best swap between unlocked cells, or nothing if no pair is left
inline auto best_swap(const Hypergraph &graph, const Vector<Side> &side,
                      const Vector<bool> &locked) -> std::optional<Swap> {
  std::optional<Swap> best;
  // which cells are left which are right of the cut
  Vector<std::size_t> left, right;
  for (std::size_t cell = 0; cell < graph.n_cells(); cell++) {
    if (locked[cell])
      continue;
    (side[cell] == Side::Left ? left : right).push_back(cell);
  }

  // sort list, larger D first
  Vector<int> d(graph.n_cells(), 0);
  for (const auto &cell : left) {
    d[cell] = gain(graph, side, cell);
  }
  for (const auto &cell : right) {
    d[cell] = gain(graph, side, cell);
  }
  const auto larger = [&](std::size_t x, std::size_t y) { return d[x] > d[y]; };
  std::stable_sort(left.begin(), left.end(), larger);
  std::stable_sort(right.begin(), right.end(), larger);

  for (const auto &a : left) {
    if (best && d[a] + d[right.front()] <= best->gain)
      break;
    for (const auto &b : right) {
      if (best && d[a] + d[b] <= best->gain)
        break;
      int g = swap_gain(graph, side, a, b);
      if (!best || g > best->gain) {
        best = Swap{a, b, g};
      }
    }
  }
  return best;
}

// One pass of KL: swap the best pair and lock it until no pair is left, then
// keep only the best prefix of swaps. Returns how much the cut dropped (>= 0).
inline auto kl_pass(const Hypergraph &graph, Vector<Side> &side,
                    Vector<bool> locked) -> int {
  Vector<Side> work_side = side;
  Vector<Swap> swaps;
  int total = 0, best_total = 0;
  std::size_t best_count = 0;
  while (const auto s = best_swap(graph, work_side, locked)) {
    work_side[s->a] = Side::Right;
    work_side[s->b] = Side::Left;
    locked[s->a] = true;
    locked[s->b] = true;
    swaps.push_back(*s);
    total += s->gain;
    if (total > best_total) {
      best_total = total;
      best_count = swaps.size();
    }
  }

  // work_side holds every swap; side only gets the best prefix
  for (std::size_t i = 0; i < best_count; i++) {
    side[swaps[i].a] = Side::Right;
    side[swaps[i].b] = Side::Left;
  }
  return best_total;
}

struct PartitionResult {
  Vector<Side> side;
  std::size_t cut;
  bool changed;
};

inline auto gkl(const Hypergraph &graph, Vector<Side> side,
                const Vector<bool> &locked) -> PartitionResult {
  if (graph.n_cells() != side.size() || graph.n_cells() != locked.size())
    throw std::invalid_argument(
        "gkl: side or locked do not have n_cells entries");
  PartitionResult res;
  res.changed = false;
  while (kl_pass(graph, side, locked) > 0) {
    res.changed = true;
  }
  res.side = side;
  res.cut = count_crossings(graph, side);
  return res;
}

} // namespace mincut
