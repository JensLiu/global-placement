#pragma once

#include "gordian/region.hpp"
#include "mincut/slot_grid.hpp"
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace mincut {

inline auto make_slot_grid(const gordian::Region &chip, std::size_t n_cells,
                           double row_height) -> SlotGrid {
  if (n_cells == 0 || row_height <= 0 || !chip.has_free_area())
    throw std::invalid_argument("make_slot_grid: no cells or no free area");
  double width = chip.x_max - chip.x_min;
  double height = chip.y_max - chip.y_min;
  std::size_t n_rows = std::lround(height / row_height);
  double ideal_w = chip.get_free_area() / (n_cells * row_height);
  std::size_t n_cols = std::ceil(width / ideal_w);
  while (true) {
    SlotGrid grid(n_cols, n_rows, chip.x_min, chip.y_min, width / n_cols,
                  row_height);

    for (const auto &o : chip.obstacles) {
      for (std::size_t row = 0; row < n_rows; row++) {
        for (std::size_t col = 0; col < n_cols; col++) {
          double fraction =
              grid.covered(col, row, o.x_min, o.y_min, o.x_max, o.y_max);
          if (fraction > 0.5) {
            grid.block(col, row);
          }
        }
      }
    }

    if (grid.available({0, n_cols, 0, n_rows}) >= n_cells)
      return grid;
    n_cols++;
    if (width / n_cols < 1)
      throw std::runtime_error("make_slot_grid: not enough free slots");
  }
}
} // namespace mincut
