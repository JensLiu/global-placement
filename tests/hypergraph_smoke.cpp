#include "commmon.h"
#include "mincut/hypergraph.hpp"
#include <cstddef>
#include <iostream>
#include <stdexcept>

int main() {
  mincut::Hypergraph graph(3);
  const auto L = mincut::Side::Left;
  const auto R = mincut::Side::Right;
  graph.add_net({0, 1});
  graph.add_net({2, 0, 0});

  const bool ok = graph.n_nets() == 2 &&
                  graph.cells_of(1) == Vector<std::size_t>{0, 2} &&
                  graph.cells_of(0) == Vector<std::size_t>{0, 1} &&
                  graph.nets_of(2) == Vector<std::size_t>{1};

  const bool crossings_ok = mincut::count_crossings(graph, {L, L, L}) == 0 &&
                            mincut::count_crossings(graph, {L, R, L}) == 1 &&
                            mincut::count_crossings(graph, {L, R, R}) == 2 &&
                            mincut::count_crossings(graph, {R, R, R}) == 0;

  graph.add_net({1});
  const bool single_ok = mincut::count_crossings(graph, {L, R, R}) == 2;

  bool throws_ok = false;
  try {
    (void)mincut::count_crossings(graph, {L, R});
  } catch (const std::invalid_argument &) {
    throws_ok = true;
  }
  bool all_ok = ok && single_ok && throws_ok && crossings_ok;
  std::cout << (all_ok ? "PASS\n" : "FAIL\n");
  return all_ok ? 0 : 1;
}
