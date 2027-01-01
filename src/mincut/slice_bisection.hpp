#pragma once

#include "commmon.h"
#include "mincut/block.hpp"
#include "mincut/block_problem.hpp"
#include "mincut/netlist.hpp"
#include "mincut/partition.hpp"
#include "mincut/quadrature.hpp"
#include "mincut/slot_grid.hpp"
#include <cstddef>
namespace mincut {

inline auto slice_bisection(const Netlist &netlist, const SlotGrid &grid,
                            Partitioner partitioner = Partitioner::FM)
    -> Vector<SlotRange> {
  const std::size_t n_cells = netlist.graph.n_cells();
  Block rest(grid.whole(), {});
  for (std::size_t cell = 0; cell < n_cells; cell++) {
    rest.cells.push_back(cell);
  }

  Vector<SlotRange> cell_slots(n_cells, grid.whole());

  // cut off one row at a time
  Vector<Block> rows;
  const std::size_t n_rows = grid.whole().row1;
  for (std::size_t line = 1; line < n_rows; line++) {
    const auto [row, above] =
        cut_block_at(netlist, rest, cell_slots, grid, line, false, partitioner);
    rows.push_back(row);
    for (const auto &cell : row.cells)
      cell_slots[cell] = row.slots;
    for (const auto &cell : above.cells)
      cell_slots[cell] = above.slots;
    rest = above;
  }
  rows.push_back(rest);

  cut_until_done(netlist, grid, rows, cell_slots, {true}, partitioner);

  return cell_slots;
}
} // namespace mincut
