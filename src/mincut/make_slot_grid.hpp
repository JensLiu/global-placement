#pragma once

#include "database/region.hpp"
#include "mincut/slot_grid.hpp"
#include <cmath>
#include <cstddef>
#include <iterator>
#include <stdexcept>

namespace mincut {

inline auto make_slot_grid(const database::Region &chip, std::size_t n_cells,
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
      const double slot_w = width / n_cols;
      // check only the slots covered by the macro
      const std::size_t col0 = std::floor((o.x_min - chip.x_min) / slot_w);
      const std::size_t col1 = std::min<std::size_t>(
          n_cols, std::ceil((o.x_max - chip.x_min) / slot_w));
      const std::size_t row0 = std::floor((o.y_min - chip.y_min) / row_height);
      const std::size_t row1 = std::min<std::size_t>(
          n_rows, std::ceil((o.y_max - chip.y_min) / row_height));
      for (std::size_t row = row0; row < row1; row++) {
        for (std::size_t col = col0; col < col1; col++) {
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
