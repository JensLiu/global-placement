#include "commmon.h"
#include "mincut/hypergraph.hpp"
#include <cstddef>
#include <iostream>

int main() {
  mincut::Hypergraph graph(3);
  graph.add_net({0, 1});
  graph.add_net({2, 0, 0});

  const bool ok = graph.n_nets() == 2 &&
                  graph.cells_of(1) == Vector<std::size_t>{0, 2} &&
                  graph.cells_of(0) == Vector<std::size_t>{0, 1} &&
                  graph.nets_of(2) == Vector<std::size_t>{1};
  std::cout << (ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
}
