#pragma once

#include "commmon.h"
#include "mincut/block.hpp"
#include "mincut/hypergraph.hpp"
#include "mincut/netlist.hpp"
#include "mincut/slot_grid.hpp"
#include <algorithm>
#include <cstddef>
namespace mincut {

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
  Hypergraph graph(n_cells + 2 + n_dummies);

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
      const double line_xy = grid.line_position(line, vertical);
      if (coordinate < line_xy)
        small.push_back(outside_left);
      else
        small.push_back(outside_right);
    }
    graph.add_net(small);
  }

  return graph;
}
} // namespace mincut
