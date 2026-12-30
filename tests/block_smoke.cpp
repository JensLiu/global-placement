// Tests for blocks: dividing one at a cut line, and finding the side of a line
// on which a range of slots lies.
#include "mincut/block.hpp"
#include "mincut/hypergraph.hpp"
#include "mincut/slot_grid.hpp"
#include <cstddef>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace {
using mincut::Block;
using mincut::side_of;
using mincut::SlotRange;
using mincut::split_block;
constexpr auto L = mincut::Side::Left;
constexpr auto R = mincut::Side::Right;

auto check(bool ok, const char *name) -> bool {
  if (!ok) {
    std::cout << "failed: " << name << '\n';
  }
  return ok;
}

auto block_is(const Block &block, const SlotRange &slots,
              const Vector<std::size_t> &cells) -> bool {
  return block.slots.col0 == slots.col0 && block.slots.col1 == slots.col1 &&
         block.slots.row0 == slots.row0 && block.slots.row1 == slots.row1 &&
         block.cells == cells;
}

// Compares side_of() with a slot by slot count, for every range in a 5 x 4
// grid and every line, in both directions.
auto side_of_matches_slots() -> bool {
  constexpr std::size_t n_cols = 5, n_rows = 4;
  for (std::size_t col0 = 0; col0 < n_cols; ++col0) {
    for (std::size_t col1 = col0 + 1; col1 <= n_cols; ++col1) {
      for (std::size_t row0 = 0; row0 < n_rows; ++row0) {
        for (std::size_t row1 = row0 + 1; row1 <= n_rows; ++row1) {
          for (const bool vertical : {true, false}) {
            const std::size_t last_line = vertical ? n_cols : n_rows;
            for (std::size_t line = 0; line <= last_line; ++line) {
              bool any_before = false, any_after = false;
              for (std::size_t i = vertical ? col0 : row0;
                   i < (vertical ? col1 : row1); ++i) {
                (i < line ? any_before : any_after) = true;
              }
              std::optional<mincut::Side> expected;
              if (any_before != any_after) {
                expected = any_before ? L : R;
              }
              if (side_of({col0, col1, row0, row1}, line, vertical) !=
                  expected) {
                std::cout << "side_of mismatch: columns [" << col0 << ", "
                          << col1 << "), rows [" << row0 << ", " << row1
                          << "), " << (vertical ? "vertical" : "horizontal")
                          << " line " << line << '\n';
                return false;
              }
            }
          }
        }
      }
    }
  }
  return true;
}

auto short_side_throws(const Block &block) -> bool {
  try {
    (void)split_block(block, 2, true, {L, R});
  } catch (const std::invalid_argument &) {
    return true;
  }
  return false;
}
} // namespace

int main() {
  // The cell IDs differ from their positions, so mixing them up is noticed.
  const Block block{{1, 5, 2, 6}, {7, 3, 9}};

  const auto [left, right] = split_block(block, 2, true, {L, R, L});
  bool ok = check(block_is(left, {1, 2, 2, 6}, {7, 9}) &&
                      block_is(right, {2, 5, 2, 6}, {3}),
                  "vertical split");

  const auto [lower, upper] = split_block(block, 5, false, {R, L, R});
  ok = check(block_is(lower, {1, 5, 2, 5}, {3}) &&
                 block_is(upper, {1, 5, 5, 6}, {7, 9}),
             "horizontal split") && ok;

  // Sides of dummies come after those of the cells and are ignored.
  const auto [first, second] = split_block(block, 2, true, {L, L, L, R, L, R});
  ok = check(block_is(first, {1, 2, 2, 6}, {7, 3, 9}) &&
                 block_is(second, {2, 5, 2, 6}, {}),
             "split with dummies") && ok;

  const auto [empty1, empty2] = split_block({{0, 2, 0, 1}, {}}, 1, true, {});
  ok = check(block_is(empty1, {0, 1, 0, 1}, {}) &&
                 block_is(empty2, {1, 2, 0, 1}, {}),
             "split without cells") && ok;
  ok = check(short_side_throws(block), "a cell without a side") && ok;

  // Ends are not included: a range may touch the line on either side.
  ok = check(side_of({0, 4, 0, 3}, 4, true) == L &&
                 side_of({4, 7, 0, 3}, 4, true) == R &&
                 !side_of({3, 5, 0, 3}, 4, true) &&
                 side_of({3, 5, 0, 1}, 1, false) == L &&
                 side_of({3, 5, 1, 3}, 1, false) == R &&
                 !side_of({3, 5, 0, 3}, 1, false),
             "side_of") && ok;
  ok = check(side_of_matches_slots(), "side_of on every range") && ok;
  // After a split, each half lies on its own side of the line.
  ok = check(side_of(left.slots, 2, true) == L &&
                 side_of(right.slots, 2, true) == R &&
                 side_of(lower.slots, 5, false) == L &&
                 side_of(upper.slots, 5, false) == R,
             "sides after a split") && ok;

  std::cout << (ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
}
