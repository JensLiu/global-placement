// Tests for the generalized Kernighan-Lin routine, from gain() up to gkl().
// Gains are checked against the real change in count_crossings().
#include "commmon.h"
#include "mincut/gkl.hpp"
#include "mincut/hypergraph.hpp"
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
constexpr auto L = mincut::Side::Left;
constexpr auto R = mincut::Side::Right;

// Checks every cell, and every swap of two cells on opposite sides, under
// every possible side assignment.
auto gains_match_crossings(const mincut::Hypergraph &graph) -> bool {
  const std::size_t n = graph.n_cells();
  for (std::size_t mask = 0; mask < (std::size_t{1} << n); ++mask) {
    Vector<mincut::Side> side(n);
    for (std::size_t cell = 0; cell < n; ++cell) {
      side[cell] = ((mask >> cell) & 1) != 0 ? R : L;
    }
    const int before = static_cast<int>(mincut::count_crossings(graph, side));
    for (std::size_t cell = 0; cell < n; ++cell) {
      auto flipped = side;
      flipped[cell] = side[cell] == L ? R : L;
      const int after =
          static_cast<int>(mincut::count_crossings(graph, flipped));
      const int actual = mincut::gain(graph, side, cell);
      if (actual != before - after) {
        std::cout << "gain mismatch: mask " << mask << ", cell " << cell
                  << ", got " << actual << ", expected " << before - after
                  << '\n';
        return false;
      }
    }
    for (std::size_t a = 0; a < n; ++a) {
      for (std::size_t b = 0; b < n; ++b) {
        if (side[a] == side[b]) {
          continue;
        }
        auto swapped = side;
        std::swap(swapped[a], swapped[b]);
        const int after =
            static_cast<int>(mincut::count_crossings(graph, swapped));
        const int actual = mincut::swap_gain(graph, side, a, b);
        if (actual != before - after) {
          std::cout << "swap_gain mismatch: mask " << mask << ", cells " << a
                    << " and " << b << ", got " << actual << ", expected "
                    << before - after << '\n';
          return false;
        }
      }
    }
  }
  return true;
}

template <typename Function> auto throws_invalid(Function function) -> bool {
  try {
    function();
  } catch (const std::invalid_argument &) {
    return true;
  }
  return false;
}

auto check(bool ok, const char *name) -> bool {
  if (!ok) {
    std::cout << "failed: " << name << '\n';
  }
  return ok;
}
} // namespace

int main() {
  mincut::Hypergraph small(3);
  small.add_net({0, 1});
  small.add_net({0, 2});
  const bool values_ok = mincut::gain(small, {L, L, L}, 0) == -2 &&
                         mincut::gain(small, {L, R, L}, 0) == 0 &&
                         mincut::gain(small, {L, R, R}, 0) == 2;

  // Larger nets, a one-cell net, an empty net and an unconnected cell (5).
  mincut::Hypergraph mixed(6);
  mixed.add_net({0, 1, 2});
  mixed.add_net({1, 2, 3, 4});
  mixed.add_net({0, 4});
  mixed.add_net({3});
  mixed.add_net({});

  // best_swap: a negative gain is still returned; no pair gives nothing.
  const auto forced =
      mincut::best_swap(small, {L, R, L}, {false, false, true});
  const bool best_ok =
      forced && forced->a == 0 && forced->b == 1 && forced->gain == -1 &&
      !mincut::best_swap(small, {L, L, L}, {false, false, false});

  // Two separate pairs, both cut at the start. One swap solves it; the pass
  // must drop the second swap, which would undo the improvement.
  mincut::Hypergraph pairs(4);
  pairs.add_net({0, 1});
  pairs.add_net({2, 3});
  const Vector<mincut::Side> start{L, R, L, R};
  const Vector<bool> free_cells(4, false), all_locked(4, true);

  auto passed = start;
  const bool pass_ok = mincut::kl_pass(pairs, passed, free_cells) == 2 &&
                       passed == Vector<mincut::Side>{R, R, L, L};

  // gkl repeats passes until nothing improves, so a wrong gain or prefix could
  // make it loop forever. Check those first and stop here if they fail.
  bool ok = check(values_ok, "gain values");
  ok = check(gains_match_crossings(small), "gains on the small graph") && ok;
  ok = check(gains_match_crossings(mixed), "gains on the mixed graph") && ok;
  ok = check(best_ok, "best_swap") && ok;
  ok = check(pass_ok, "kl_pass") && ok;
  if (!ok) {
    std::cout << "FAIL\n";
    return 1;
  }

  const auto solved = mincut::gkl(pairs, start, free_cells);
  const auto again = mincut::gkl(pairs, solved.side, free_cells);
  const auto stuck = mincut::gkl(pairs, start, all_locked);
  const bool gkl_ok = solved.cut == 0 && solved.changed && again.cut == 0 &&
                      !again.changed && again.side == solved.side &&
                      stuck.cut == 2 && !stuck.changed && stuck.side == start;

  // Empty slots are dummies: vertices without nets. Swapping cells 0 and 1
  // cannot help; moving one of them into the other side's empty slot can.
  mincut::Hypergraph with_dummies(4); // cells 0 and 1, dummies 2 and 3
  with_dummies.add_net({0, 1});
  const auto moved = mincut::gkl(with_dummies, start, free_cells);
  const bool dummy_ok =
      mincut::swap_gain(with_dummies, start, 0, 1) == 0 &&
      mincut::swap_gain(with_dummies, start, 0, 3) == 1 && moved.changed &&
      moved.cut == 0 && moved.side[0] == moved.side[1] &&
      moved.side[2] == moved.side[3] && moved.side[0] != moved.side[2];

  const bool throws_ok =
      throws_invalid([&] { (void)mincut::swap_gain(small, {L, L, L}, 0, 1); }) &&
      throws_invalid([&] { (void)mincut::gkl(pairs, {L, R}, free_cells); }) &&
      throws_invalid([&] { (void)mincut::gkl(pairs, start, {false}); });

  ok = check(gkl_ok, "gkl") && ok;
  ok = check(dummy_ok, "dummies") && ok;
  ok = check(throws_ok, "invalid arguments") && ok;
  std::cout << (ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
}
