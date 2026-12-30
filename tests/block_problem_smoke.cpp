// Tests for cutting one block (Algorithm 3 of the paper): the graph with its
// cells, one vertex for everything outside on each side of the line, and
// dummies; the starting sides; and the whole cut.
#include "mincut/block.hpp"
#include "mincut/block_problem.hpp"
#include "mincut/hypergraph.hpp"
#include "mincut/netlist.hpp"
#include "mincut/slot_grid.hpp"
#include <cstddef>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <utility>

namespace {
using mincut::Block;
using mincut::cut_block;
using mincut::grown_sides;
using mincut::Hypergraph;
using mincut::initial_sides;
using mincut::make_block_graph;
using mincut::nets_of_cells;
using mincut::Netlist;
using mincut::recut_block;
using mincut::SlotGrid;
using mincut::SlotRange;
using Ids = Vector<std::size_t>;
constexpr auto L = mincut::Side::Left;
constexpr auto R = mincut::Side::Right;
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

auto graph_is(const Hypergraph &graph, std::size_t n_vertices,
              const Vector<Ids> &nets) -> bool {
  bool ok = graph.n_cells() == n_vertices && graph.n_nets() == nets.size();
  for (std::size_t net = 0; ok && net < nets.size(); ++net) {
    ok = graph.cells_of(net) == nets[net];
  }
  if (!ok) {
    std::cout << "got " << graph.n_cells() << " vertices and nets";
    for (std::size_t net = 0; net < graph.n_nets(); ++net) {
      std::cout << " {";
      for (const auto vertex : graph.cells_of(net)) {
        std::cout << ' ' << vertex;
      }
      std::cout << " }";
    }
    std::cout << '\n';
  }
  return ok;
}

auto block_is(const Block &block, const SlotRange &slots, const Ids &cells)
    -> bool {
  return block.slots.col0 == slots.col0 && block.slots.col1 == slots.col1 &&
         block.slots.row0 == slots.row0 && block.slots.row1 == slots.row1 &&
         block.cells == cells;
}

auto halves_are(const std::optional<std::pair<Block, Block>> &halves,
                const Block &first, const Block &second) -> bool {
  return halves && block_is(halves->first, first.slots, first.cells) &&
         block_is(halves->second, second.slots, second.cells);
}

template <typename Function> auto throws(Function function) -> bool {
  try {
    function();
  } catch (const std::invalid_argument &) {
    return true;
  }
  return false;
}

auto test_initial_sides() -> bool {
  using Sides = Vector<mincut::Side>;
  // The two vertices after the cells are "outside" and do not use a slot.
  bool ok = check(initial_sides(3, 1, 2) == Sides{L, L, R, L, R, R} &&
                      initial_sides(3, 1, 3) == Sides{L, L, L, L, R, R} &&
                      initial_sides(1, 3, 2) == Sides{L, L, R, L, R, R} &&
                      initial_sides(2, 0, 1) == Sides{L, R, L, R} &&
                      initial_sides(0, 2, 1) == Sides{L, R, L, R},
                  "initial_sides");
  return check(throws([] { (void)initial_sides(2, 1, 4); }),
               "initial_sides with too few vertices") && ok;
}

auto test_grown_sides() -> bool {
  using Sides = Vector<mincut::Side>;
  // outside left (4) - 1 - 3 - 0 - 2 - outside right (5)
  Hypergraph chain(6);
  chain.add_net({4, 1});
  chain.add_net({1, 3});
  chain.add_net({3, 0});
  chain.add_net({0, 2});
  chain.add_net({2, 5});
  bool ok = check(grown_sides(chain, 4, 0) == Sides{R, R, R, R, L, R} &&
                      grown_sides(chain, 4, 1) == Sides{R, L, R, R, L, R} &&
                      grown_sides(chain, 4, 2) == Sides{R, L, R, L, L, R} &&
                      grown_sides(chain, 4, 3) == Sides{L, L, R, L, L, R},
                  "grown_sides follows the nets");

  // With 0 and 1 on the left, cell 2 shares one net with them and cell 3 two.
  // The net of 0, 1 and 2 must not count twice.
  Hypergraph shared(6);
  shared.add_net({4, 0});
  shared.add_net({4, 1});
  shared.add_net({0, 1, 2});
  shared.add_net({0, 3});
  shared.add_net({1, 3});
  ok = check(grown_sides(shared, 4, 3) == Sides{L, L, R, L, L, R},
             "grown_sides counts a net once") && ok;

  // One cell, "outside" (1 and 2) and three dummies.
  ok = check(grown_sides(Hypergraph(6), 1, 3) == Sides{L, L, R, L, L, R},
             "grown_sides with dummies") && ok;
  return check(throws([&] { (void)grown_sides(chain, 4, 5); }),
               "grown_sides with too few vertices") && ok;
}

auto test_recut_block() -> bool {
  const SlotGrid row(4, 1, 100, 50, 10, 2);
  const SlotGrid column(1, 4, 100, 50, 10, 2);
  const SlotRange left{0, 2, 0, 1}, right{2, 4, 0, 1};
  const SlotRange lower{0, 1, 0, 2}, upper{0, 1, 2, 4};
  bool ok = true;

  {
    // All cells are on the wrong side.
    Netlist netlist{Hypergraph(10), {}};
    add_net(netlist, {7}, {{140, 58}}); // right, above
    add_net(netlist, {3}, {{140, 58}});
    add_net(netlist, {9}, {{100, 50}}); // left, below
    add_net(netlist, {5}, {{100, 50}});
    const Vector<SlotRange> cell_slots(10, SlotRange{0, 4, 0, 4});
    Block first{left, {7, 3}}, second{right, {9, 5}};
    ok = check(recut_block(netlist, first, second, cell_slots, row, true) &&
                   block_is(first, left, {9, 5}) &&
                   block_is(second, right, {7, 3}),
               "vertical recut") && ok;
    ok = check(!recut_block(netlist, first, second, cell_slots, row, true) &&
                   block_is(first, left, {9, 5}) &&
                   block_is(second, right, {7, 3}),
               "nothing left to improve") && ok;
    Block below{lower, {7, 3}}, above{upper, {9, 5}};
    ok = check(recut_block(netlist, below, above, cell_slots, column, false) &&
                   block_is(below, lower, {9, 5}) &&
                   block_is(above, upper, {7, 3}),
               "horizontal recut") && ok;
  }
  {
    // One empty slot in each half: 9 can join 7 without pushing it out.
    Netlist netlist{Hypergraph(10), {}};
    add_net(netlist, {7}, {{100, 51}});
    add_net(netlist, {9}, {{100, 51}});
    Block first{left, {7}}, second{right, {9}};
    ok = check(recut_block(netlist, first, second,
                           Vector<SlotRange>(10, SlotRange{0, 4, 0, 1}), row,
                           true) &&
                   block_is(first, left, {7, 9}) && block_is(second, right, {}),
               "recut with empty slots") && ok;
  }
  {
    // Cell 2 is in another block. As long as that block crosses the line it
    // says nothing; once it lies on the right, cell 7 follows it.
    Netlist netlist{Hypergraph(10), {}};
    add_net(netlist, {2, 7}, {});
    Vector<SlotRange> cell_slots(10, SlotRange{0, 4, 0, 1});
    Block first{left, {7}}, second{right, {3}};
    ok = check(!recut_block(netlist, first, second, cell_slots, row, true) &&
                   block_is(first, left, {7}) && block_is(second, right, {3}),
               "recut without new information") && ok;
    cell_slots[2] = right;
    ok = check(recut_block(netlist, first, second, cell_slots, row, true) &&
                   first.cells.size() + second.cells.size() == 2 &&
                   !second.cells.empty() && second.cells.front() == 7,
               "recut with new information") && ok;
  }
  return ok;
}

auto test_cut_block() -> bool {
  // Slots of 10 x 2, with the lower left corner at (100, 50).
  const SlotGrid row(4, 1, 100, 50, 10, 2);
  const SlotGrid column(1, 4, 100, 50, 10, 2);
  const SlotRange row_slots{0, 4, 0, 1}, column_slots{0, 1, 0, 4};
  const Ids cells{7, 3, 9, 5}; // 7 and 3 start on the left
  bool ok = true;

  {
    // Swapping 7 and 5 leaves no net cut.
    Netlist netlist{Hypergraph(10), {}};
    add_net(netlist, {7, 9}, {});
    add_net(netlist, {3, 5}, {});
    add_net(netlist, {7}, {{140, 58}}); // right, above
    add_net(netlist, {5}, {{100, 50}}); // left, below
    ok = check(halves_are(cut_block(netlist, {row_slots, cells},
                                    Vector<SlotRange>(10, row_slots), row,
                                    true),
                          {{0, 2, 0, 1}, {3, 5}}, {{2, 4, 0, 1}, {7, 9}}),
               "vertical cut") && ok;
    ok = check(halves_are(cut_block(netlist, {column_slots, cells},
                                    Vector<SlotRange>(10, column_slots),
                                    column, false),
                          {{0, 1, 0, 2}, {3, 5}}, {{0, 1, 2, 4}, {7, 9}}),
               "horizontal cut") && ok;
  }
  {
    // All cells are on the wrong side. Exchanging the pins would remove more
    // cut nets than any swap of two cells, so the pins have to be locked.
    Netlist netlist{Hypergraph(10), {}};
    add_net(netlist, {7}, {{140, 51}});
    add_net(netlist, {3}, {{140, 51}});
    add_net(netlist, {9}, {{100, 51}});
    add_net(netlist, {5}, {{100, 51}});
    ok = check(halves_are(cut_block(netlist, {row_slots, cells},
                                    Vector<SlotRange>(10, row_slots), row,
                                    true),
                          {{0, 2, 0, 1}, {9, 5}}, {{2, 4, 0, 1}, {7, 3}}),
               "pins are locked") && ok;
  }
  // The same for one pin at a time: three cells have to move to its side.
  for (const bool pin_on_left : {true, false}) {
    const SlotGrid six(6, 1, 100, 50, 10, 2);
    const SlotRange slots{0, 6, 0, 1};
    const Ids starts_left{7, 3, 9}, starts_right{5, 8, 1};
    Netlist netlist{Hypergraph(10), {}};
    for (const auto cell : pin_on_left ? starts_right : starts_left) {
      add_net(netlist, {cell}, {{pin_on_left ? 100.0 : 160.0, 51}});
    }
    ok = check(halves_are(cut_block(netlist, {slots, {7, 3, 9, 5, 8, 1}},
                                    Vector<SlotRange>(10, slots), six, true),
                          {{0, 3, 0, 1}, starts_right},
                          {{3, 6, 0, 1}, starts_left}),
               pin_on_left ? "left pin is locked" : "right pin is locked") &&
         ok;
  }
  {
    // Cell 7 follows cell 2, in the block on the right, into an empty slot.
    const SlotGrid wide(8, 1, 100, 50, 10, 2);
    Vector<SlotRange> cell_slots(10, row_slots);
    cell_slots[2] = {4, 8, 0, 1};
    Netlist netlist{Hypergraph(10), {}};
    add_net(netlist, {2, 7}, {});
    ok = check(halves_are(cut_block(netlist, {row_slots, {7}}, cell_slots, wide,
                                    true),
                          {{0, 2, 0, 1}, {}}, {{2, 4, 0, 1}, {7}}),
               "empty slots and another block") && ok;
  }
  {
    // Three free slots: one on the left of line 2 and two on the right.
    SlotGrid blocked = row;
    blocked.block(0, 0);
    const Netlist netlist{Hypergraph(10), {}};
    ok = check(halves_are(cut_block(netlist, {row_slots, {7, 3, 9}},
                                    Vector<SlotRange>(10, row_slots), blocked,
                                    true),
                          {{0, 2, 0, 1}, {7}}, {{2, 4, 0, 1}, {3, 9}}),
               "blocked slot") && ok;
    ok = check(throws([&] {
                 (void)cut_block(netlist, {row_slots, cells},
                                 Vector<SlotRange>(10, row_slots), blocked,
                                 true);
               }),
               "more cells than free slots") && ok;
    ok = check(!cut_block(netlist, {column_slots, {7}},
                          Vector<SlotRange>(10, column_slots), column, true),
               "one column cannot be cut vertically") && ok;
  }
  return ok;
}
} // namespace

int main() {
  Hypergraph ring(4);
  ring.add_net({0, 1});
  ring.add_net({1, 2});
  ring.add_net({2, 3});
  ring.add_net({0, 3});
  bool ok = check(nets_of_cells(ring, {0, 1}) == Ids{0, 1, 3} &&
                      nets_of_cells(ring, {2}) == Ids{1, 2} &&
                      nets_of_cells(ring, {}).empty(),
                  "nets_of_cells");

  // 8 x 6 slots of 10 x 2, with the lower left corner at (100, 50), so that
  // line numbers and coordinates cannot be confused. The block to cut covers
  // columns 2..5 and rows 1..4 and holds the cells 7, 3 and 9. In its graph
  // these are 0, 1 and 2; 3 is outside left (or below), 4 outside right (or
  // above).
  const SlotGrid grid(8, 6, 100, 50, 10, 2);
  const Block block{{2, 6, 1, 5}, {7, 3, 9}};
  Vector<SlotRange> cell_slots(10, SlotRange{0, 8, 0, 6});
  for (const auto cell : block.cells) {
    cell_slots[cell] = block.slots;
  }
  cell_slots[0] = {0, 2, 0, 1}; // left of and below both lines
  cell_slots[1] = {6, 8, 5, 6}; // right of and above both lines
  cell_slots[2] = {0, 8, 0, 6}; // crosses both lines
  cell_slots[4] = {0, 4, 3, 6}; // touches both lines: left of one, above other

  // Vertical line 4 is at x = 140, horizontal line 3 at y = 56.
  {
    Netlist netlist{Hypergraph(10), {}};
    add_net(netlist, {7, 3}, {});
    add_net(netlist, {0, 1}, {{100, 50}}); // does not touch the block
    add_net(netlist, {0, 7}, {});
    add_net(netlist, {1, 3}, {});
    add_net(netlist, {2, 9}, {}); // cell 2 could end up on either side
    add_net(netlist, {4, 9}, {});
    add_net(netlist, {0, 1, 7, 9}, {});
    ok = check(graph_is(make_block_graph(netlist, block, cell_slots, grid, 4,
                                         true, 2),
                        7,
                        {{0, 1}, {0, 3}, {1, 4}, {2}, {2, 3}, {0, 2, 3, 4}}),
               "cells, vertical cut") && ok;
    ok = check(graph_is(make_block_graph(netlist, block, cell_slots, grid, 3,
                                         false, 0),
                        5,
                        {{0, 1}, {0, 3}, {1, 4}, {2}, {2, 4}, {0, 2, 3, 4}}),
               "cells, horizontal cut") && ok;
  }
  {
    Netlist netlist{Hypergraph(10), {}};
    add_net(netlist, {7}, {{139, 57}});             // left, above
    add_net(netlist, {3}, {{141, 55}});             // right, below
    add_net(netlist, {9}, {{140, 56}});             // exactly on both lines
    add_net(netlist, {7}, {{101, 51}, {102, 52}});  // two pins, same side
    add_net(netlist, {3, 9}, {{101, 51}, {179, 61}}); // both sides
    ok = check(graph_is(make_block_graph(netlist, block, cell_slots, grid, 4,
                                         true, 0),
                        5, {{0, 3}, {1, 4}, {2, 4}, {0, 3}, {1, 2, 3, 4}}),
               "fixed pins, vertical cut") && ok;
    ok = check(graph_is(make_block_graph(netlist, block, cell_slots, grid, 3,
                                         false, 0),
                        5, {{0, 4}, {1, 3}, {2, 4}, {0, 3}, {1, 2, 3, 4}}),
               "fixed pins, horizontal cut") && ok;
  }

  ok = test_initial_sides() && ok;
  ok = test_grown_sides() && ok;
  ok = test_cut_block() && ok;
  ok = test_recut_block() && ok;

  std::cout << (ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
}
