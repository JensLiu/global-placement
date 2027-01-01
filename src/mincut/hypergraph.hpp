#pragma once
#include "commmon.h"
#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <utility>

namespace mincut {

class Hypergraph {
public:
  explicit Hypergraph(std::size_t n_cells) : nets_of_cell__(n_cells) {}

  void add_net(Vector<std::size_t> cells) {
    // sort cells and remove duplicates
    std::sort(cells.begin(), cells.end());
    cells.erase(std::unique(cells.begin(), cells.end()), cells.end());
    // work out this nets number
    const std::size_t net_num = n_nets();
    // add the number to nets of cell
    for (const auto &cell : cells) {
      nets_of_cell__.at(cell).push_back(net_num);
    }
    // store the cells in cells of net
    cells_of_net__.push_back(std::move(cells));
  }

  auto n_cells() const -> std::size_t { return nets_of_cell__.size(); }

  auto n_nets() const -> std::size_t { return cells_of_net__.size(); }

  auto cells_of(std::size_t net) const -> const Vector<std::size_t> & {
    return cells_of_net__.at(net);
  }

  auto nets_of(std::size_t cell) const -> const Vector<std::size_t> & {
    return nets_of_cell__.at(cell);
  }

private:
  Vector<Vector<std::size_t>> cells_of_net__;
  Vector<Vector<std::size_t>> nets_of_cell__;
};

enum class Side { Left, Right };

inline auto count_crossings(const Hypergraph &graph, const Vector<Side> &side)
    -> std::size_t {
  if (side.size() != graph.n_cells()) {
    throw std::invalid_argument(
        "count_crossings: side size != number of cells");
  }
  std::size_t crossings = 0;
  auto nets = graph.n_nets();
  for (std::size_t net = 0; net < nets; net++) {
    const auto &cells = graph.cells_of(net);
    bool seen_left = false, seen_right = false;
    for (const auto &cell : cells) {
      seen_left = seen_left || side[cell] == Side::Left;
      seen_right = seen_right || side[cell] == Side::Right;
      if (seen_right && seen_left) {
        crossings++;
        break;
      }
    }
  }
  return crossings;
}

} // namespace mincut
