#pragma once

#include "commmon.h"
#include "mincut/gkl.hpp"
#include "mincut/hypergraph.hpp"
#include <cstddef>
#include <optional>
#include <set>
#include <stdexcept>

namespace mincut {

struct Netcount {
  int left = 0;
  int right = 0;
};

// count the number of cells that are on each side for each net
inline auto count_sides(const Hypergraph &graph, const Vector<Side> &sides)
    -> Vector<Netcount> {
  Vector<Netcount> res;
  const std::size_t nets = graph.n_nets();
  for (std::size_t net = 0; net < nets; net++) {
    Netcount current_count;
    for (const auto &cell : graph.cells_of(net)) {
      if (sides[cell] == Side::Left)
        current_count.left++;
      else
        current_count.right++;
    }
    res.push_back(current_count);
  }
  return res;
}

inline auto initial_gains(const Hypergraph &graph, const Vector<Side> &sides)
    -> Vector<int> {
  Vector<int> res;
  std::size_t n_cells = graph.n_cells();
  for (std::size_t i = 0; i < n_cells; i++) {
    res.push_back(gain(graph, sides, i));
  }
  return res;
}

struct Candidate {
  int gain;
  std::size_t cell;
};

// sorting rule: the highest gain first; with equal gains, the lowest number
struct HighestGainFirst {
  auto operator()(const Candidate &a, const Candidate &b) const -> bool {
    if (a.gain != b.gain)
      return a.gain > b.gain;
    return a.cell < b.cell;
  }
};

// the cells that may still move, sorted by gain on each side
class FreeCells {
public:
  FreeCells(const Vector<int> &gains, const Vector<Side> &side,
            const Vector<bool> &locked) {
    for (std::size_t cell = 0; cell < gains.size(); cell++) {
      if (!locked[cell])
        cells_on(side[cell]).insert({gains[cell], cell});
    }
  }

  auto best(Side side) const -> std::optional<std::size_t> {
    const auto &cells = side == Side::Left ? left__ : right__;
    if (cells.empty())
      return std::nullopt;
    return cells.begin()->cell;
  }

  void remove(std::size_t cell, Side side, int gain) {
    cells_on(side).erase({gain, cell});
  }

  // puts the cell in its new place; does nothing if it may not move
  void change_gain(std::size_t cell, Side side, int old_gain, int new_gain) {
    if (cells_on(side).erase({old_gain, cell}) == 1)
      cells_on(side).insert({new_gain, cell});
  }

private:
  using Cells = std::set<Candidate, HighestGainFirst>;

  auto cells_on(Side side) -> Cells & {
    return side == Side::Left ? left__ : right__;
  }

  Cells left__;
  Cells right__;
};

// moves the cell to the other side, where it stays for the rest of the pass
inline void move_cell(const Hypergraph &graph, std::size_t cell,
                      Vector<Side> &side, Vector<Netcount> &counts,
                      Vector<int> &gains, FreeCells &free_cells) {
  Side from = side[cell];
  Side to = from == Side::Left ? Side::Right : Side::Left;
  free_cells.remove(cell, from, gains[cell]);
  side[cell] = to;
  for (const auto &net : graph.nets_of(cell)) {
    if (from == Side::Left) {
      counts[net].left--;
      counts[net].right++;
    } else {
      counts[net].left++;
      counts[net].right--;
    }
  }
  for (const auto &net : graph.nets_of(cell)) {
    const int n_from =
        from == Side::Left ? counts[net].left : counts[net].right;
    const int n_to = from == Side::Left ? counts[net].right : counts[net].left;
    // nobody was or is alone on a side, so this net changes no gain
    if (n_from >= 2 && n_to >= 3)
      continue;
    for (const auto &c : graph.cells_of(net)) {
      const int new_gain = gain(graph, side, c);
      if (new_gain != gains[c]) {
        free_cells.change_gain(c, side[c], gains[c], new_gain);
        gains[c] = new_gain;
      }
    }
  }
}

inline auto fm_pass(const Hypergraph &graph, Vector<Side> &sides,
                    const Vector<bool> &locked) -> int {
  Vector<Side> work_side = sides;
  auto counts = count_sides(graph, work_side);
  auto gains = initial_gains(graph, work_side);
  FreeCells free_cells(gains, work_side, locked);
  Vector<std::size_t> moves;
  int total = 0, best_total = 0;
  std::size_t best_count = 0;
  int balance = 0;
  // find the best moves
  while (true) {
    auto best_left = free_cells.best(Side::Left);
    auto best_right = free_cells.best(Side::Right);
    if (balance == 1)
      best_left.reset();
    if (balance == -1)
      best_right.reset();
    std::size_t chosen_cell;
    if (!best_left && !best_right)
      break;
    else if (best_left && !best_right) {
      chosen_cell = *best_left;
    } else if (!best_left && best_right) {
      chosen_cell = *best_right;
    } else {
      if (gains[*best_left] >= gains[*best_right]) {
        chosen_cell = *best_left;
      } else {
        chosen_cell = *best_right;
      }
    }
    total += gains[chosen_cell];
    balance += (work_side[chosen_cell] == Side::Left) ? 1 : -1;
    move_cell(graph, chosen_cell, work_side, counts, gains, free_cells);
    moves.push_back(chosen_cell);
    if (balance == 0 && total > best_total) {
      best_total = total;
      best_count = moves.size();
    }
  }
  // do the best moves, changing the cells to the other side
  for (std::size_t i = 0; i < best_count; i++) {
    const std::size_t cell = moves[i];
    sides[cell] = (sides[cell] == Side::Left) ? Side::Right : Side::Left;
  }

  return best_total;
}

// repeat the passes until one of them finds nothing better
inline auto fm(const Hypergraph &graph, Vector<Side> sides,
               const Vector<bool> &locked) -> PartitionResult {
  if (graph.n_cells() != sides.size() || graph.n_cells() != locked.size())
    throw std::invalid_argument(
        "fm: sides or locked do not have n_cells entries");
  PartitionResult res;
  res.changed = false;
  while (fm_pass(graph, sides, locked) > 0) {
    res.changed = true;
  }
  res.side = sides;
  res.cut = count_crossings(graph, sides);
  return res;
}

} // namespace mincut
