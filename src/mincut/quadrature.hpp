#pragma once

#include "commmon.h"
#include "mincut/block.hpp"
#include "mincut/block_problem.hpp"
#include "mincut/netlist.hpp"
#include "mincut/slot_grid.hpp"
#include <cstddef>
#include <iterator>
#include <utility>
namespace mincut {

inline auto quadrature(const Netlist &netlist, const SlotGrid &grid)
    -> Vector<SlotRange> {
  const std::size_t n_cells = netlist.graph.n_cells();

  // create one block with all
  Block all(grid.whole(), {});
  for (std::size_t cell = 0; cell < n_cells; cell++) {
    all.cells.push_back(cell);
  }

  Vector<Block> blocks{all};
  Vector<SlotRange> cell_slots(n_cells, grid.whole());

  bool any_cut = true;
  while (any_cut) {
    any_cut = false;
    for (const bool vertical : {true, false}) {
      Vector<Block> next;
      for (const auto &block : blocks) {
        const auto halves =
            cut_block(netlist, block, cell_slots, grid, vertical);
        if (!halves) {
          next.push_back(block);
          continue;
        }
        const auto &[first, second] = *halves;
        next.push_back(first);
        next.push_back(second);
        for (const auto &cell : first.cells) {
          cell_slots[cell] = first.slots;
        }
        for (const auto &cell : second.cells) {
          cell_slots[cell] = second.slots;
        }
        any_cut = true;
      }
      blocks = std::move(next);
    }
  }
  return cell_slots;
}

inline auto cell_positions(const Vector<SlotRange> &cell_slots,
                           const SlotGrid &grid) -> Vector<Pair<double>> {
  Vector<Pair<double>> positions;
  for (const auto &slots : cell_slots) {
    for (std::size_t row = slots.row0; row < slots.row1; row++) {
      for (std::size_t col = slots.col0; col < slots.col1; col++) {
        if (grid.available({col, col + 1, row, row + 1}) == 1) {
          positions.push_back(grid.slot_centre(col, row));
        }
      }
    }
  }
  return positions;
}
} // namespace mincut
