// Tests for make_slot_grid(): enough free slots for the cells, none of them
// mostly under a macro.
#include "database/region.hpp"
#include "mincut/make_slot_grid.hpp"
#include "mincut/slot_grid.hpp"
#include <cmath>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
using database::Obstacle;
using database::Region;
using mincut::make_slot_grid;
using mincut::SlotGrid;

auto check(bool ok, const char *name) -> bool {
  if (!ok) {
    std::cout << "failed: " << name << '\n';
  }
  return ok;
}

auto near(double actual, double expected) -> bool {
  return std::abs(actual - expected) < 1e-9;
}

// A 30 x 8 chip with its lower left corner at (x, y). Macros are given
// relative to that corner.
auto make_chip(double x, double y, const Vector<Obstacle> &macros) -> Region {
  Region chip{{}, x, y, x + 30, y + 8};
  for (const auto &m : macros) {
    chip.obstacles.push_back({m.x_min + x, m.y_min + y, m.x_max + x,
                              m.y_max + y});
  }
  return chip;
}

// The grid must have exactly this size. block() throws outside the grid; it is
// called on a copy, so the grid itself does not change.
auto has_size(const SlotGrid &grid, std::size_t n_cols, std::size_t n_rows)
    -> bool {
  const auto inside = [&](std::size_t col, std::size_t row) {
    SlotGrid copy = grid;
    try {
      copy.block(col, row);
    } catch (const std::out_of_range &) {
      return false;
    }
    return true;
  };
  return inside(n_cols - 1, n_rows - 1) && !inside(n_cols, 0) &&
         !inside(0, n_rows);
}

// A slot must be blocked exactly when one macro covers more than half of it.
auto blocks_the_right_slots(const SlotGrid &grid, const Region &chip,
                            std::size_t n_cols, std::size_t n_rows) -> bool {
  for (std::size_t row = 0; row < n_rows; ++row) {
    for (std::size_t col = 0; col < n_cols; ++col) {
      bool expect_free = true;
      for (const auto &o : chip.obstacles) {
        if (grid.covered(col, row, o.x_min, o.y_min, o.x_max, o.y_max) > 0.5) {
          expect_free = false;
        }
      }
      const bool is_free = grid.available({col, col + 1, row, row + 1}) == 1;
      if (is_free != expect_free) {
        std::cout << "wrong slot: column " << col << ", row " << row
                  << (is_free ? " is free" : " is blocked") << '\n';
        return false;
      }
    }
  }
  return true;
}

// Rows are 2 high, so every chip has 4 of them.
auto grid_is(const Region &chip, std::size_t n_cells, std::size_t n_cols,
             std::size_t n_free) -> bool {
  const auto grid = make_slot_grid(chip, n_cells, 2);
  if (!has_size(grid, n_cols, 4)) {
    std::cout << "wrong grid size for " << n_cells << " cells\n";
    return false;
  }
  const double slot_w = 30.0 / static_cast<double>(n_cols);
  const auto [first_x, first_y] = grid.slot_centre(0, 0);
  const auto [last_x, last_y] = grid.slot_centre(n_cols - 1, 3);
  return grid.available({0, n_cols, 0, 4}) == n_free && n_free >= n_cells &&
         near(first_x, chip.x_min + slot_w / 2) && near(first_y, chip.y_min + 1) &&
         near(last_x, chip.x_max - slot_w / 2) && near(last_y, chip.y_max - 1) &&
         blocks_the_right_slots(grid, chip, n_cols, 4);
}

template <typename Error>
auto throws(const Region &chip, std::size_t n_cells, double row_height)
    -> bool {
  try {
    (void)make_slot_grid(chip, n_cells, row_height);
  } catch (const Error &) {
    return true;
  }
  return false;
}
} // namespace

int main() {
  bool ok = check(grid_is(make_chip(0, 0, {}), 25, 7, 28), "no macro");

  const Vector<Obstacle> macro{{10, 0, 20, 4}};
  ok = check(grid_is(make_chip(0, 0, macro), 25, 8, 28), "one macro") && ok;
  // 10 columns leave only 32 free slots, so an 11th is needed.
  ok = check(grid_is(make_chip(0, 0, macro), 33, 11, 38), "one more column") &&
       ok;
  ok = check(grid_is(make_chip(100, 50, macro), 33, 11, 38) &&
                 grid_is(make_chip(-100, -50, macro), 33, 11, 38),
             "shifted chip") && ok;

  // Macros in opposite corners of the chip, touching its edges.
  const Vector<Obstacle> corners{{0, 0, 7, 4}, {23, 4, 30, 8}};
  ok = check(grid_is(make_chip(0, 0, corners), 40, 14, 44), "two macros") && ok;

  // A tap cell covers too little of a slot to block it.
  ok = check(grid_is(make_chip(0, 0, {{1, 0, 1.2, 2}}), 25, 7, 28),
             "small fixed cell") && ok;

  const auto empty = make_chip(0, 0, {});
  const auto full = make_chip(0, 0, {{0, 0, 30, 8}});
  ok = check(throws<std::invalid_argument>(empty, 0, 2) &&
                 throws<std::invalid_argument>(empty, 25, 0) &&
                 throws<std::invalid_argument>(full, 25, 2),
             "invalid input") && ok;
  // There is free area, but every slot is more than half covered.
  const auto stripes = make_chip(
      0, 0, {{0, 0, 30, 1.1}, {0, 2, 30, 3.1}, {0, 4, 30, 5.1}, {0, 6, 30, 7.1}});
  ok = check(throws<std::runtime_error>(stripes, 5, 2), "no usable slot") && ok;

  std::cout << (ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
}
