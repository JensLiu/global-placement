#pragma once

#include "commmon.h"
#include "mincut/hypergraph.hpp"
#include "mincut/slot_grid.hpp"
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <utility>

namespace mincut {
struct Block {
  SlotRange slots;
  Vector<std::size_t> cells;
};

inline auto split_block(const Block &block, std::size_t line, bool vertical,
                        const Vector<Side> &side) -> std::pair<Block, Block> {
  if (side.size() < block.cells.size())
    throw std::invalid_argument("split_block: a cell has no side");
  Block first{block.slots, {}};
  Block second{block.slots, {}};

  if (vertical) {
    first.slots.col1 = line;
    second.slots.col0 = line;
  } else {
    first.slots.row1 = line;
    second.slots.row0 = line;
  }

  for (std::size_t i = 0; i < block.cells.size(); i++) {
    if (side[i] == Side::Left) {
      first.cells.push_back(block.cells[i]);
    } else {
      second.cells.push_back(block.cells[i]);
    }
  }
  return {first, second};
}

// side of a line on which a whole range lies, or nothing if it crosses it
inline auto side_of(const SlotRange &range, std::size_t line, bool vertical)
    -> std::optional<Side> {
  const std::size_t begin = vertical ? range.col0 : range.row0;
  const std::size_t end = vertical ? range.col1 : range.row1;

  // if the range ends at or before the line, return left,
  // if it starts at or after the line, return right
  if (begin >= line)
    return Side::Right;
  if (end <= line)
    return Side::Left;
  return std::nullopt;
}
} // namespace mincut
