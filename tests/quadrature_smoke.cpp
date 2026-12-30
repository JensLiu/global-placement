// Tests for quadrature and slice/bisection: cutting the whole grid until every
// cell has exactly one free slot of its own.
#include "mincut/hypergraph.hpp"
#include "mincut/netlist.hpp"
#include "mincut/quadrature.hpp"
#include "mincut/slice_bisection.hpp"
#include "mincut/slot_grid.hpp"
#include <cstddef>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
using mincut::Hypergraph;
using mincut::Netlist;
using mincut::Partitioner;
using mincut::quadrature;
using mincut::slice_bisection;
using mincut::SlotGrid;
using mincut::SlotRange;
using Ids = Vector<std::size_t>;
using Pins = Vector<Pair<double>>;

auto check(bool ok, const char *name) -> bool {
  if (!ok) {
    std::cout << "failed: " << name << '\n';
  }
  return ok;
}

void add_net(Netlist &netlist, const Ids &cells, const Pins &pins) {
  netlist.graph.add_net(cells);
  netlist.fixed_pins.push_back(pins);
}

auto is_free(const SlotGrid &grid, std::size_t col, std::size_t row) -> bool {
  return grid.available({col, col + 1, row, row + 1}) == 1;
}

// Every cell must have exactly one free slot, and no slot may be used twice.
auto is_legal(const Vector<SlotRange> &cell_slots, const SlotGrid &grid,
              std::size_t n_cells) -> bool {
  const auto all = grid.whole();
  Vector<int> used(all.col1 * all.row1, 0);
  if (cell_slots.size() != n_cells) {
    return false;
  }
  for (const auto &slots : cell_slots) {
    if (grid.available(slots) != 1) {
      return false;
    }
    for (std::size_t row = slots.row0; row < slots.row1; ++row) {
      for (std::size_t col = slots.col0; col < slots.col1; ++col) {
        if (is_free(grid, col, row) && ++used[row * all.col1 + col] > 1) {
          return false;
        }
      }
    }
  }
  return true;
}

// Random netlists on grids of every shape up to 5 x 4, some slots blocked.
auto random_grids_are_legal() -> bool {
  std::mt19937 random(1);
  for (std::size_t n_cols = 1; n_cols <= 5; ++n_cols) {
    for (std::size_t n_rows = 1; n_rows <= 4; ++n_rows) {
      for (int repeat = 0; repeat < 5; ++repeat) {
        SlotGrid grid(n_cols, n_rows, 100, 50, 10, 2);
        for (std::size_t i = random() % 4; i > 0; --i) {
          grid.block(random() % n_cols, random() % n_rows);
        }
        // Full on the first repeat, otherwise with empty slots.
        const std::size_t n_free = grid.available(grid.whole());
        const std::size_t n_cells =
            repeat == 0 ? n_free : random() % (n_free + 1);
        Netlist netlist{Hypergraph(n_cells), {}};
        for (std::size_t net = 0; net < n_cells; ++net) {
          add_net(netlist, {random() % n_cells, random() % n_cells}, {});
        }
        for (const auto partitioner : {Partitioner::FM, Partitioner::KL}) {
          if (!is_legal(quadrature(netlist, grid, partitioner), grid,
                        n_cells) ||
              !is_legal(slice_bisection(netlist, grid, partitioner), grid,
                        n_cells)) {
            std::cout << "not legal: " << n_cells << " cells on " << n_cols
                      << " x " << n_rows << " slots\n";
            return false;
          }
        }
      }
    }
  }
  return true;
}

// Four cells in a row of four slots. The pins pull 0 and 1 to the left half and
// 2 and 3 to the right half. Cell 0 is also connected to 2 and 3, so inside the
// left half it belongs on the right. That is only visible if the slots of 2 and
// 3 were updated after the first cut.
auto cells_find_their_slots() -> bool {
  const SlotGrid grid(4, 1, 100, 50, 10, 2);
  const Pins left{{100, 51}}, right{{140, 51}};
  Netlist netlist{Hypergraph(4), {}};
  add_net(netlist, {0}, left);
  add_net(netlist, {1}, left);
  add_net(netlist, {0, 2}, {});
  add_net(netlist, {0, 3}, {});
  add_net(netlist, {2}, right);
  add_net(netlist, {3}, right);
  add_net(netlist, {3}, right);
  const auto cell_slots = quadrature(netlist, grid);
  const Ids expected{1, 0, 2, 3};
  if (!is_legal(cell_slots, grid, 4)) {
    return false;
  }
  for (std::size_t cell = 0; cell < 4; ++cell) {
    if (cell_slots[cell].col0 != expected[cell]) {
      std::cout << "cell " << cell << " is in column " << cell_slots[cell].col0
                << " instead of " << expected[cell] << '\n';
      return false;
    }
  }
  return true;
}

// Two columns of two slots. Cell 0 is pulled up and down equally by its own
// pins, and also connected to cell 1, which belongs in the upper right slot.
// The left column is cut first, when the place of cell 1 is still unknown, so
// only a second sweep moves cell 0 up.
auto second_sweep_improves() -> bool {
  const SlotGrid grid(2, 2, 100, 50, 10, 2);
  const Pair<double> left_low{100, 50}, left_high{100, 54};
  const Pair<double> right_high{120, 54};
  Netlist netlist{Hypergraph(2), {}};
  for (int i = 0; i < 2; ++i) {
    add_net(netlist, {0}, {left_low});
    add_net(netlist, {0}, {left_high});
    add_net(netlist, {1}, {right_high});
  }
  add_net(netlist, {0, 1}, {});
  const auto cell_slots = quadrature(netlist, grid);
  return is_legal(cell_slots, grid, 2) && cell_slots[0].col0 == 0 &&
         cell_slots[0].row0 == 1 && cell_slots[1].col0 == 1 &&
         cell_slots[1].row0 == 1;
}

// Two columns and three rows. Every cell is pinned to the centre of one slot, so
// slicing has to find its row and bisecting its column.
auto slices_find_rows_and_columns() -> bool {
  const SlotGrid grid(2, 3, 100, 50, 10, 2);
  const Vector<Pair<std::size_t>> expected{{1, 2}, {0, 0}, {1, 1},
                                           {0, 2}, {1, 0}, {0, 1}};
  Netlist netlist{Hypergraph(6), {}};
  for (std::size_t cell = 0; cell < 6; ++cell) {
    const auto [col, row] = expected[cell];
    add_net(netlist, {cell}, {grid.slot_centre(col, row)});
  }
  const auto cell_slots = slice_bisection(netlist, grid);
  bool ok = is_legal(cell_slots, grid, 6);
  for (std::size_t cell = 0; ok && cell < 6; ++cell) {
    ok = cell_slots[cell].col0 == expected[cell].first &&
         cell_slots[cell].row0 == expected[cell].second;
  }
  return ok;
}

auto too_many_cells_throw() -> bool {
  try {
    (void)quadrature({Hypergraph(5), {}}, SlotGrid(2, 2));
  } catch (const std::invalid_argument &) {
    return true;
  }
  return false;
}
} // namespace

int main() {
  bool ok = check(cells_find_their_slots(), "cells find their slots");
  ok = check(second_sweep_improves(), "second sweep") && ok;
  ok = check(slices_find_rows_and_columns(), "slice/bisection") && ok;
  ok = check(random_grids_are_legal(), "random grids") && ok;
  ok = check(quadrature({Hypergraph(0), {}}, SlotGrid(3, 2)).empty() &&
                 slice_bisection({Hypergraph(0), {}}, SlotGrid(3, 2)).empty(),
             "no cells") && ok;
  ok = check(too_many_cells_throw(), "more cells than free slots") && ok;

  std::cout << (ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
}
