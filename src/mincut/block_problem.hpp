#pragma once

#include "commmon.h"
#include "mincut/block.hpp"
#include "mincut/hypergraph.hpp"
#include "mincut/netlist.hpp"
#include "mincut/partition.hpp"
#include "mincut/slot_grid.hpp"
#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <utility>
namespace mincut {

// vertices for everything outside the block: one on the left, one on the right
inline constexpr std::size_t n_outside = 2;

inline auto nets_of_cells(const Hypergraph &graph,
                          const Vector<std::size_t> &cells)
    -> Vector<std::size_t> {
  Vector<std::size_t> res;
  for (const auto &cell : cells) {
    const auto &nets = graph.nets_of(cell);
    for (const auto &net : nets) {
      res.push_back(net);
    }
  }
  std::sort(res.begin(), res.end());
  res.erase(std::unique(res.begin(), res.end()), res.end());
  return res;
}

inline auto make_block_graph(const Netlist &netlist, const Block &block,
                             const Vector<SlotRange> &cell_slots,
                             const SlotGrid &grid, std::size_t line,
                             bool vertical, std::size_t n_dummies)
    -> Hypergraph {

  const std::size_t n_cells = block.cells.size();
  const std::size_t outside_left = n_cells;
  const std::size_t outside_right = n_cells + 1;
  const double line_xy = grid.line_position(line, vertical);
  Hypergraph graph(n_cells + n_outside + n_dummies);

  Map<std::size_t, std::size_t> position;
  for (std::size_t i = 0; i < n_cells; i++) {
    position[block.cells[i]] = i; // map each cell a new id inside the block
  }

  for (const auto net : nets_of_cells(netlist.graph, block.cells)) {
    Vector<std::size_t> small;

    for (const auto cell : netlist.graph.cells_of(net)) {
      const auto found = position.find(cell);
      if (found != position.end()) {
        small.push_back(found->second);
        continue;
      }
      // cell is outside
      const auto where = side_of(cell_slots[cell], line, vertical);
      if (where == Side::Left)
        small.push_back(outside_left);
      if (where == Side::Right)
        small.push_back(outside_right);
    }

    for (const auto &[x, y] : netlist.fixed_pins[net]) {
      // fixed pin
      const double coordinate = vertical ? x : y;
      if (coordinate < line_xy)
        small.push_back(outside_left);
      else
        small.push_back(outside_right);
    }
    graph.add_net(small);
  }

  return graph;
}

inline auto initial_sides(std::size_t n_cells, std::size_t n_dummies,
                          std::size_t n_left) -> Vector<Side> {
  if (n_left > n_cells + n_dummies)
    throw std::invalid_argument("initial_sides: not enough vertices");
  Vector<Side> res(n_cells + n_outside + n_dummies, Side::Right);

  res[n_cells] = Side::Left; // outside left

  for (std::size_t i = 0; i < n_left; i++) {
    const std::size_t vertex = i < n_cells ? i : i + n_outside;
    res[vertex] = Side::Left;
  }
  return res;
}

inline auto grown_sides(const Hypergraph &graph, std::size_t n_cells,
                        std::size_t n_left) -> Vector<Side> {
  if (n_left + n_outside > graph.n_cells()) {
    throw std::invalid_argument("grown_sides: not enough vertices");
  }
  Vector<Side> res(graph.n_cells(), Side::Right);
  Vector<int> links(graph.n_cells(), 0);
  Vector<bool> reached(graph.n_nets(), false);

  // puts a vertex on the left and updtes links
  const auto move_left = [&](std::size_t vertex) {
    res[vertex] = Side::Left;
    for (const auto &net : graph.nets_of(vertex)) {
      if (reached[net])
        continue;
      reached[net] = true;
      for (const auto &cell : graph.cells_of(net)) {
        links[cell]++;
      }
    }
  };

  move_left(n_cells); // outside left

  for (std::size_t i = 0; i < n_left; i++) {
    if (i >= n_cells) { // no cell then use dummy
      move_left(i + n_outside);
      continue;
    }
    std::optional<std::size_t> best;
    for (std::size_t cell = 0; cell < n_cells; cell++) {
      if (res[cell] == Side::Left)
        continue;
      if (!best || links[cell] > links[*best])
        best = cell;
    }
    move_left(*best);
  }
  return res;
}

inline auto cut_block_at(const Netlist &netlist, const Block &block,
                         const Vector<SlotRange> &cell_slots,
                         const SlotGrid &grid, std::size_t line, bool vertical,
                         Partitioner partitioner = Partitioner::FM)
    -> std::pair<Block, Block> {
  const std::size_t n_cells = block.cells.size();
  const std::size_t n_free = grid.available(block.slots);
  if (n_cells > n_free)
    throw std::invalid_argument("cut_block: more cells than free slots");
  std::size_t dummies = n_free - n_cells;
  // free slots on the left
  SlotRange left = block.slots;
  if (vertical)
    left.col1 = line;
  else
    left.row1 = line;
  std::size_t left_free = grid.available(left);
  const Hypergraph graph = make_block_graph(netlist, block, cell_slots, grid,
                                            line, vertical, dummies);

  auto side = grown_sides(graph, n_cells, left_free);
  Vector<bool> locked(graph.n_cells(), false);
  locked[n_cells] = true;     // outside left
  locked[n_cells + 1] = true; // outside right

  auto res = partition(graph, side, locked, partitioner);
  return split_block(block, line, vertical, res.side);
}

inline auto cut_block(const Netlist &netlist, const Block &block,
                      const Vector<SlotRange> &cell_slots, const SlotGrid &grid,
                      bool vertical,
                      Partitioner partitioner = Partitioner::FM)
    -> std::optional<std::pair<Block, Block>> {
  auto line = grid.bisect(block.slots, vertical);
  if (!line)
    return std::nullopt;
  return cut_block_at(netlist, block, cell_slots, grid, *line, vertical,
                      partitioner);
}

inline auto recut_block(const Netlist &netlist, Block &first, Block &second,
                        const Vector<SlotRange> &cell_slots,
                        const SlotGrid &grid, bool vertical,
                        Partitioner partitioner = Partitioner::FM) -> bool {
  auto line = vertical ? second.slots.col0 : second.slots.row0;
  Block whole = first;
  if (vertical)
    whole.slots.col1 = second.slots.col1;
  else
    whole.slots.row1 = second.slots.row1;
  for (const auto &cell : second.cells) {
    whole.cells.push_back(cell);
  }

  std::size_t dummies_whole = grid.available(whole.slots) - whole.cells.size();
  std::size_t dummies_left = grid.available(first.slots) - first.cells.size();

  const Hypergraph graph = make_block_graph(netlist, whole, cell_slots, grid,
                                            line, vertical, dummies_whole);

  const std::size_t n_cells = whole.cells.size();
  Vector<Side> side(graph.n_cells(), Side::Right);
  side[n_cells] = Side::Left; // outside left
  for (std::size_t i = 0; i < first.cells.size(); i++) {
    side[i] = Side::Left;
  }
  for (std::size_t i = 0; i < dummies_left; i++) {
    side[i + n_cells + n_outside] = Side::Left;
  }

  Vector<bool> locked(graph.n_cells(), false);
  locked[n_cells] = true;
  locked[n_cells + 1] = true;
  const auto res = partition(graph, side, locked, partitioner);
  if (!res.changed)
    return false;
  std::tie(first, second) = split_block(whole, line, vertical, res.side);
  return true;
}

} // namespace mincut
