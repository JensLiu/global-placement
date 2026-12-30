#pragma once
#include "commmon.h"
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <stdexcept>

namespace mincut {

struct SlotRange {
  std::size_t col0, col1, row0, row1;
};

class SlotGrid {
public:
  SlotGrid(std::size_t n_cols, std::size_t n_rows); // all slots available
  void block(std::size_t col, std::size_t row);     // mark as unavailable
  auto available(const SlotRange &range) const -> std::size_t; // count
  auto bisect(const SlotRange &range, bool vertical) const
      -> std::optional<std::size_t>;

private:
  Vector<bool> blocked__; // n_cols x n_rows slots, row by row
  std::size_t n_cols__;
  std::size_t n_rows__;
};

inline SlotGrid::SlotGrid(std::size_t n_cols, std::size_t n_rows)
    : blocked__(n_cols * n_rows), n_cols__(n_cols), n_rows__(n_rows) {}

inline void SlotGrid::block(std::size_t col, std::size_t row) {
  if (col >= n_cols__ || row >= n_rows__)
    throw std::out_of_range("SlotGrid::block: slot outside the grid");
  blocked__[row * n_cols__ + col] = true;
}

inline auto SlotGrid::available(const SlotRange &range) const -> std::size_t {
  std::size_t res = 0;
  for (std::size_t row = range.row0; row < range.row1; row++) {
    for (std::size_t col = range.col0; col < range.col1; col++) {
      if (!blocked__[row * n_cols__ + col])
        res++;
    }
  }
  return res;
}

inline auto SlotGrid::bisect(const SlotRange &range, bool vertical) const
    -> std::optional<std::size_t> {
  std::size_t total = available(range);
  std::optional<std::size_t> best;
  long best_difference = 0;
  const std::size_t begin = vertical ? range.col0 : range.row0;
  const std::size_t end = vertical ? range.col1 : range.row1;
  for (std::size_t i = begin + 1; i < end; i++) {
    // left half for a vertical cut, lower half for a horizontal one
    SlotRange left = range;
    if (vertical)
      left.col1 = i;
    else
      left.row1 = i;
    const std::size_t low = available(left);

    // one side would have no free slots
    if (low == 0 || low == total)
      continue;
    const long difference =
        std::abs(2 * static_cast<long>(low) - static_cast<long>(total));
    if (!best || difference < best_difference) {
      best = i;
      best_difference = difference;
    }
  }
  return best;
}

} // namespace mincut
