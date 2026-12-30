#pragma once

#include "commmon.h"
#include "mincut/block.hpp"
#include "mincut/block_problem.hpp"
#include "mincut/netlist.hpp"
#include "mincut/partition.hpp"
#include "mincut/slot_grid.hpp"
#include <cstddef>
#include <iterator>
#include <utility>
namespace mincut {

// limit on repeated sweeps per round, in case blocks keep changing each other
inline constexpr int max_sweeps = 10;

inline void cut_until_done(const Netlist &netlist, const SlotGrid &grid,
                           Vector<Block> blocks, Vector<SlotRange> &cell_slots,
                           const Vector<bool> &directions,
                           Partitioner partitioner) {

  const auto update_slots = [&](const Block &block) {
    for (const auto &cell : block.cells) {
      cell_slots[cell] = block.slots;
    }
  };

  bool any_cut = true;
  while (any_cut) {
    any_cut = false;
    for (const bool vertical : directions) {
      Vector<Block> next;
      Vector<std::size_t> pairs; // position in next of the first half of a cut
      for (const auto &block : blocks) {
        const auto halves =
            cut_block(netlist, block, cell_slots, grid, vertical, partitioner);
        if (!halves) {
          next.push_back(block);
          continue;
        }
        const auto &[first, second] = *halves;
        pairs.push_back(next.size());
        next.push_back(first);
        next.push_back(second);
        update_slots(first);
        update_slots(second);
        any_cut = true;
      }

      // all blocks are cut now: improve each cut again until nothing changes
      bool improved = true;
      for (int sweep = 0; improved && sweep < max_sweeps; sweep++) {
        improved = false;
        for (const auto i : pairs) {
          if (recut_block(netlist, next[i], next[i + 1], cell_slots, grid,
                          vertical, partitioner)) {
            update_slots(next[i]);
            update_slots(next[i + 1]);
            improved = true;
          }
        }
      }
      blocks = std::move(next);
    }
  }
}

inline auto quadrature(const Netlist &netlist, const SlotGrid &grid,
                       Partitioner partitioner = Partitioner::FM)
    -> Vector<SlotRange> {
  const std::size_t n_cells = netlist.graph.n_cells();

  // create one block with all
  Block all(grid.whole(), {});
  for (std::size_t cell = 0; cell < n_cells; cell++) {
    all.cells.push_back(cell);
  }

  Vector<SlotRange> cell_slots(n_cells, grid.whole());
  cut_until_done(netlist, grid, {all}, cell_slots, {true, false},
                 partitioner);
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
