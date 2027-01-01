// Tests for the slot grid: counting free slots, choosing a bisection line, and
// slot positions and coverage in chip coordinates.
#include "mincut/slot_grid.hpp"
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace {
using mincut::SlotGrid;
using mincut::SlotRange;

auto check(bool ok, const char *name) -> bool {
  if (!ok) {
    std::cout << "failed: " << name << '\n';
  }
  return ok;
}

auto near(double actual, double expected) -> bool {
  return std::abs(actual - expected) < 1e-9;
}

auto centre_is(const SlotGrid &grid, std::size_t col, std::size_t row, double x,
               double y) -> bool {
  const auto [actual_x, actual_y] = grid.slot_centre(col, row);
  return near(actual_x, x) && near(actual_y, y);
}

auto block_throws(SlotGrid &grid, std::size_t col, std::size_t row) -> bool {
  try {
    grid.block(col, row);
  } catch (const std::out_of_range &) {
    return true;
  }
  return false;
}

// Checks bisect() on every range of the grid, in both directions: the line must
// leave free slots on both sides, and no other line may be more even (or equally
// even and earlier).
auto bisect_is_best(const SlotGrid &grid, std::size_t n_cols,
                    std::size_t n_rows) -> bool {
  for (std::size_t col0 = 0; col0 < n_cols; ++col0) {
    for (std::size_t col1 = col0 + 1; col1 <= n_cols; ++col1) {
      for (std::size_t row0 = 0; row0 < n_rows; ++row0) {
        for (std::size_t row1 = row0 + 1; row1 <= n_rows; ++row1) {
          for (const bool vertical : {true, false}) {
            std::optional<std::size_t> expected;
            long smallest = 0;
            const std::size_t end = vertical ? col1 : row1;
            for (std::size_t line = (vertical ? col0 : row0) + 1; line < end;
                 ++line) {
              const auto low = static_cast<long>(
                  vertical ? grid.available({col0, line, row0, row1})
                           : grid.available({col0, col1, row0, line}));
              const auto high = static_cast<long>(
                  vertical ? grid.available({line, col1, row0, row1})
                           : grid.available({col0, col1, line, row1}));
              if (low == 0 || high == 0) {
                continue;
              }
              if (!expected || std::abs(low - high) < smallest) {
                expected = line;
                smallest = std::abs(low - high);
              }
            }
            if (grid.bisect({col0, col1, row0, row1}, vertical) != expected) {
              std::cout << "bisect mismatch: columns [" << col0 << ", " << col1
                        << "), rows [" << row0 << ", " << row1 << "), "
                        << (vertical ? "vertical" : "horizontal") << '\n';
              return false;
            }
          }
        }
      }
    }
  }
  return true;
}
} // namespace

int main() {
  //  row 2  [ ][ ][ ][ ]
  //  row 1  [ ][X][X][ ]
  //  row 0  [ ][ ][ ][ ]
  SlotGrid grid(4, 3);
  bool ok = check(grid.available({0, 4, 0, 3}) == 12, "empty grid");
  grid.block(1, 1);
  grid.block(2, 1);
  grid.block(2, 1); // blocking twice must not count twice

  ok = check(grid.available({0, 4, 0, 3}) == 10 &&
                 grid.available({0, 4, 1, 2}) == 2 &&
                 grid.available({1, 3, 0, 3}) == 4 &&
                 grid.available({1, 3, 1, 2}) == 0 &&
                 grid.available({2, 2, 0, 3}) == 0,
             "available") && ok;

  ok = check(grid.bisect({0, 4, 0, 3}, true) == 2 &&
                 grid.bisect({0, 4, 1, 2}, true) == 1,
             "vertical bisect") && ok;
  // Rows 1 and 2 are equally good; the first one wins.
  ok = check(grid.bisect({0, 4, 0, 3}, false) == 1, "horizontal bisect") && ok;
  ok = check(!grid.bisect({0, 4, 1, 2}, false) &&  // a single row
                 !grid.bisect({0, 1, 0, 3}, true) && // a single column
                 !grid.bisect({1, 3, 1, 2}, true),   // no free slots
             "no possible cut") && ok;
  ok = check(bisect_is_best(grid, 4, 3), "bisect on every range") && ok;

  // Uneven free slots: the best line is not the geometric middle.
  SlotGrid uneven(6, 2);
  for (std::size_t col = 0; col < 3; ++col) {
    uneven.block(col, 0);
  }
  uneven.block(0, 1);
  uneven.block(1, 1);
  ok = check(uneven.bisect({0, 6, 0, 2}, true) == 4 &&
                 bisect_is_best(uneven, 6, 2),
             "uneven grid") && ok;

  ok = check(block_throws(grid, 4, 0) && block_throws(grid, 0, 3) &&
                 grid.available({0, 4, 0, 3}) == 10,
             "block outside the grid") && ok;

  // Slots of 3.75 x 2, first at the origin, then with the corner at (100, 50).
  const SlotGrid chip(8, 4, 0, 0, 3.75, 2);
  const SlotGrid shifted(8, 4, 100, 50, 3.75, 2);
  ok = check(centre_is(grid, 0, 0, 0.5, 0.5) && // default: unit slots
                 centre_is(chip, 2, 0, 9.375, 1) &&
                 centre_is(shifted, 2, 1, 109.375, 53),
             "slot_centre") && ok;
  ok = check(near(chip.line_position(2, true), 7.5) &&
                 near(chip.line_position(3, false), 6) &&
                 near(shifted.line_position(2, true), 107.5) &&
                 near(shifted.line_position(0, false), 50) && // bottom edge
                 near(shifted.line_position(8, true), 130),   // right edge
             "line_position") && ok;
  const auto all = chip.whole();
  ok = check(all.col0 == 0 && all.col1 == 8 && all.row0 == 0 && all.row1 == 4,
             "whole") && ok;

  // A macro over x = 10..20, y = 0..4.
  ok = check(near(chip.covered(2, 0, 10, 0, 20, 4), 1.0 / 3) && // left edge
                 near(chip.covered(5, 0, 10, 0, 20, 4), 1.0 / 3) && // right edge
                 near(chip.covered(3, 1, 10, 0, 20, 4), 1),
             "covered: under the macro") && ok;
  ok = check(near(chip.covered(0, 0, 10, 0, 20, 4), 0) &&     // left of it
                 near(chip.covered(3, 2, 10, 0, 20, 4), 0) && // touches its top
                 // Left of and above: both overlaps are negative, and must not
                 // multiply to a positive area.
                 near(chip.covered(0, 3, 10, 0, 20, 4), 0),
             "covered: outside the macro") && ok;
  // Slot (0, 0) is 3.75 x 2: a macro inside it, and one over its upper half.
  ok = check(near(chip.covered(0, 0, 1, 0.5, 2.5, 1.5), 1.5 / 7.5) &&
                 near(chip.covered(0, 0, -5, 1, 5, 9), 0.5),
             "covered: partly in both directions") && ok;
  ok = check(near(shifted.covered(2, 0, 110, 50, 120, 54), 1.0 / 3),
             "covered: shifted grid") && ok;

  std::cout << (ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
}
