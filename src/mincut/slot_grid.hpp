#pragma once
#include "commmon.h"
#include <algorithm>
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
  SlotGrid(std::size_t n_cols, std::size_t n_rows, double x_min = 0,
           double y_min = 0, double slot_w = 1,
           double slot_h = 1);                  // all slots available
  void block(std::size_t col, std::size_t row); // mark as unavailable
  auto available(const SlotRange &range) const -> std::size_t; // count
  auto bisect(const SlotRange &range, bool vertical) const
      -> std::optional<std::size_t>;
  auto slot_centre(std::size_t col, std::size_t row) const -> Pair<double>;
  // fraction of slot covered by the rectangle [x0, x1] x [y0, y1]
  auto covered(std::size_t col, std::size_t row, double x0, double y0,
               double x1, double y1) const -> double;
  auto line_position(std::size_t line, bool vertical) const -> double;
  // return all slots of the grid
  auto whole() const -> SlotRange;

private:
  Vector<bool> blocked__; // n_cols x n_rows slots, row by row
  std::size_t n_cols__;
  std::size_t n_rows__;
  double x_min__, y_min__;   // lower left corner of the grid
  double slot_w__, slot_h__; // size of one slot
};

inline SlotGrid::SlotGrid(std::size_t n_cols, std::size_t n_rows, double x_min,
                          double y_min, double slot_w, double slot_h)
    : blocked__(n_cols * n_rows), n_cols__(n_cols), n_rows__(n_rows),
      x_min__(x_min), y_min__(y_min), slot_w__(slot_w), slot_h__(slot_h) {}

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

inline auto SlotGrid::slot_centre(std::size_t col, std::size_t row) const
    -> Pair<double> {
  double x = x_min__ + (col + 0.5) * slot_w__;
  double y = y_min__ + (row + 0.5) * slot_h__;
  return {x, y};
}

inline auto SlotGrid::covered(std::size_t col, std::size_t row, double x0,
                              double y0, double x1, double y1) const -> double {
  double left_edge = x_min__ + col * slot_w__;
  double right_edge = left_edge + slot_w__;
  double bottom_edge = y_min__ + row * slot_h__;
  double top_edge = bottom_edge + slot_h__;

  // no overlap gives a negative length: use 0
  double shared_width =
      std::max(0.0, std::min(right_edge, x1) - std::max(left_edge, x0));
  double shared_height =
      std::max(0.0, std::min(top_edge, y1) - std::max(bottom_edge, y0));

  double shared_area = shared_width * shared_height;
  double slot_area = slot_w__ * slot_h__;

  return shared_area / slot_area;
}

// coordinate of a cut line
inline auto SlotGrid::line_position(std::size_t line, bool vertical) const
    -> double {
  double res = vertical ? x_min__ + line * slot_w__ : y_min__ + line * slot_h__;
  return res;
}

inline auto SlotGrid::whole() const -> SlotRange {
  return {0, n_cols__, 0, n_rows__};
}

} // namespace mincut
