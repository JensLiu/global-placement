// Tests for the Fiduccia-Mattheyses routine, from count_sides() up to fm().
// Everything FM keeps up to date is compared with a calculation from scratch.
#include "commmon.h"
#include "mincut/fm.hpp"
#include "mincut/hypergraph.hpp"
#include <algorithm>
#include <cstddef>
#include <iostream>
#include <limits>
#include <optional>
#include <random>
#include <stdexcept>

namespace {
using mincut::Hypergraph;
using mincut::Side;
constexpr auto L = Side::Left;
constexpr auto R = Side::Right;

auto check(bool ok, const char *name) -> bool {
  if (!ok) {
    std::cout << "failed: " << name << '\n';
  }
  return ok;
}

auto opposite(Side side) -> Side { return side == L ? R : L; }

auto n_left(const Vector<Side> &side) -> std::ptrdiff_t {
  return std::count(side.begin(), side.end(), L);
}

auto cut_of(const Hypergraph &graph, const Vector<Side> &side) -> int {
  return static_cast<int>(mincut::count_crossings(graph, side));
}

auto same_counts(const Vector<mincut::Netcount> &a,
                 const Vector<mincut::Netcount> &b) -> bool {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                    [](const auto &x, const auto &y) {
                      return x.left == y.left && x.right == y.right;
                    });
}

struct Problem {
  Hypergraph graph;
  Vector<Side> side;
  Vector<bool> locked;
};

// Includes empty and one-cell nets, repeated cells and cells without nets.
auto random_problem(std::mt19937 &random) -> Problem {
  const std::size_t n = 1 + random() % 9;
  const std::size_t n_nets = random() % 18;
  Problem problem{Hypergraph(n), {}, {}};
  for (std::size_t net = 0; net < n_nets; ++net) {
    Vector<std::size_t> cells(random() % 5);
    for (auto &cell : cells) {
      cell = random() % n;
    }
    problem.graph.add_net(cells);
  }
  for (std::size_t cell = 0; cell < n; ++cell) {
    problem.side.push_back(random() % 2 == 0 ? L : R);
    problem.locked.push_back(random() % 6 == 0);
  }
  return problem;
}

auto counts_match(const Problem &problem) -> bool {
  const auto counts = mincut::count_sides(problem.graph, problem.side);
  if (counts.size() != problem.graph.n_nets()) {
    return false;
  }
  for (std::size_t net = 0; net < counts.size(); ++net) {
    int left = 0, right = 0;
    for (const auto cell : problem.graph.cells_of(net)) {
      (problem.side[cell] == L ? left : right)++;
    }
    if (counts[net].left != left || counts[net].right != right) {
      return false;
    }
  }
  return true;
}

auto gains_match(const Problem &problem) -> bool {
  const auto gains = mincut::initial_gains(problem.graph, problem.side);
  if (gains.size() != problem.side.size()) {
    return false;
  }
  for (std::size_t cell = 0; cell < gains.size(); ++cell) {
    auto flipped = problem.side;
    flipped[cell] = opposite(flipped[cell]);
    if (gains[cell] !=
        cut_of(problem.graph, problem.side) - cut_of(problem.graph, flipped)) {
      return false;
    }
  }
  return true;
}

// The best cell found by looking at all of them.
auto slow_best(const Vector<int> &gains, const Vector<Side> &side,
               const Vector<bool> &locked, Side from)
    -> std::optional<std::size_t> {
  std::optional<std::size_t> best;
  for (std::size_t cell = 0; cell < gains.size(); ++cell) {
    if (side[cell] == from && !locked[cell] &&
        (!best || gains[cell] > gains[*best])) {
      best = cell;
    }
  }
  return best;
}

// Moves random cells and compares everything with fresh values each time.
auto moves_match(const Problem &problem, std::mt19937 &random) -> bool {
  auto side = problem.side;
  auto expected = side;
  auto counts = mincut::count_sides(problem.graph, side);
  auto gains = mincut::initial_gains(problem.graph, side);
  auto locked = problem.locked;
  mincut::FreeCells free_cells(gains, side, locked);
  for (int move = 0; move < 8; ++move) {
    const std::size_t cell = random() % side.size();
    expected[cell] = opposite(expected[cell]);
    mincut::move_cell(problem.graph, cell, side, counts, gains, free_cells);
    locked[cell] = true;
    if (side != expected ||
        !same_counts(counts, mincut::count_sides(problem.graph, expected)) ||
        gains != mincut::initial_gains(problem.graph, expected) ||
        free_cells.best(L) != slow_best(gains, side, locked, L) ||
        free_cells.best(R) != slow_best(gains, side, locked, R)) {
      return false;
    }
  }
  return true;
}

// The gain must be real, both sides must keep their number of cells, and locked
// cells must stay where they are.
auto valid_change(const Problem &problem, const Vector<Side> &side, int gain)
    -> bool {
  if (side.size() != problem.side.size() || gain < 0 ||
      n_left(side) != n_left(problem.side) ||
      cut_of(problem.graph, problem.side) - cut_of(problem.graph, side) !=
          gain) {
    return false;
  }
  for (std::size_t cell = 0; cell < side.size(); ++cell) {
    if (problem.locked[cell] && side[cell] != problem.side[cell]) {
      return false;
    }
  }
  return true;
}

// The same pass as fm_pass, but simple and slow: every gain is counted again
// from the cut. Ties go to the left side, then to the lowest cell number.
auto slow_pass(const Problem &problem, Vector<Side> &side) -> int {
  auto work = side;
  auto best_side = side;
  auto locked = problem.locked;
  int total = 0, best_total = 0, balance = 0;
  while (true) {
    std::optional<std::size_t> chosen;
    int chosen_gain = 0;
    for (const Side from : {L, R}) {
      if ((balance == 1 && from == L) || (balance == -1 && from == R)) {
        continue;
      }
      for (std::size_t cell = 0; cell < work.size(); ++cell) {
        if (work[cell] != from || locked[cell]) {
          continue;
        }
        auto flipped = work;
        flipped[cell] = opposite(from);
        const int gain =
            cut_of(problem.graph, work) - cut_of(problem.graph, flipped);
        if (!chosen || gain > chosen_gain) {
          chosen = cell;
          chosen_gain = gain;
        }
      }
    }
    if (!chosen) {
      break;
    }
    total += chosen_gain;
    balance += work[*chosen] == L ? 1 : -1;
    work[*chosen] = opposite(work[*chosen]);
    locked[*chosen] = true;
    if (balance == 0 && total > best_total) {
      best_total = total;
      best_side = work;
    }
  }
  side = best_side;
  return best_total;
}

auto passes_match(const Problem &problem) -> bool {
  auto side = problem.side;
  auto expected = problem.side;
  const int gain = mincut::fm_pass(problem.graph, side, problem.locked);
  return gain == slow_pass(problem, expected) && side == expected &&
         valid_change(problem, side, gain);
}

// The smallest cut over every allowed division.
auto best_cut(const Problem &problem) -> int {
  const std::size_t n = problem.side.size();
  int best = std::numeric_limits<int>::max();
  for (std::size_t mask = 0; mask < (std::size_t{1} << n); ++mask) {
    Vector<Side> side(n);
    bool allowed = true;
    for (std::size_t cell = 0; cell < n; ++cell) {
      side[cell] = ((mask >> cell) & 1) != 0 ? L : R;
      allowed =
          allowed && (!problem.locked[cell] || side[cell] == problem.side[cell]);
    }
    if (allowed && n_left(side) == n_left(problem.side)) {
      best = std::min(best, cut_of(problem.graph, side));
    }
  }
  return best;
}

auto throws_invalid(const Hypergraph &graph, const Vector<Side> &side,
                    const Vector<bool> &locked) -> bool {
  try {
    (void)mincut::fm(graph, side, locked);
  } catch (const std::invalid_argument &) {
    return true;
  }
  return false;
}
} // namespace

int main() {
  // Cells 0 and 1 on the left, 2 and 3 on the right; then cell 1 moves right.
  Hypergraph small(4);
  small.add_net({0, 1});
  small.add_net({1, 2});
  small.add_net({0, 1, 3});
  small.add_net({2, 3});
  Vector<Side> side{L, L, R, R};
  auto counts = mincut::count_sides(small, side);
  auto gains = mincut::initial_gains(small, side);
  bool ok = check(same_counts(counts, {{2, 0}, {1, 1}, {2, 1}, {0, 2}}),
                  "count_sides on the example");
  ok = check(gains == Vector<int>{-1, 0, 0, 0}, "initial_gains on the example") &&
       ok;
  const Vector<bool> none(4, false);
  mincut::FreeCells free_cells(gains, side, none);
  mincut::move_cell(small, 1, side, counts, gains, free_cells);
  ok = check(side == Vector<Side>{L, R, R, R} &&
                 same_counts(counts, {{1, 1}, {0, 2}, {1, 2}, {0, 2}}) &&
                 gains == Vector<int>{2, 0, -2, -1},
             "move_cell on the example") &&
       ok;

  // Cell 1 has moved, so it is not free any more. Of 2 and 3, the higher gain
  // wins although it is negative; ties go to the lowest number.
  bool free_ok = free_cells.best(L) == 0u && free_cells.best(R) == 3u;
  free_cells.change_gain(2, R, -2, -1);
  free_ok = free_ok && free_cells.best(R) == 2u;
  free_cells.remove(0, L, 2);
  free_cells.change_gain(0, L, 2, 5); // removed: must not come back
  free_ok = free_ok && !free_cells.best(L);
  const mincut::FreeCells some(gains, side, {true, false, false, false});
  ok = check(free_ok && !some.best(L) && some.best(R) == 1u, "FreeCells") && ok;

  // Both nets are cut. Cells 0 and 3 solve it, and the two moves after them
  // must be dropped again.
  Hypergraph pairs(4);
  pairs.add_net({0, 2});
  pairs.add_net({1, 3});
  const Vector<Side> start{L, L, R, R};
  auto passed = start;
  ok = check(mincut::fm_pass(pairs, passed, none) == 2 &&
                 passed == Vector<Side>{R, L, R, L},
             "fm_pass on the example") &&
       ok;

  std::mt19937 random(1);
  bool counts_ok = true, gains_ok = true, moves_ok = true, passes_ok = true;
  for (int i = 0; i < 2000; ++i) {
    const Problem problem = random_problem(random);
    counts_ok = counts_ok && counts_match(problem);
    gains_ok = gains_ok && gains_match(problem);
    moves_ok = moves_ok && moves_match(problem, random);
    passes_ok = passes_ok && passes_match(problem);
  }
  ok = check(counts_ok, "count_sides on random graphs") && ok;
  ok = check(gains_ok, "initial_gains on random graphs") && ok;
  ok = check(moves_ok, "move_cell on random graphs") && ok;
  ok = check(passes_ok, "fm_pass on random graphs") && ok;

  // fm repeats passes until nothing improves, so a wrong gain could make it
  // loop forever. Stop here if anything above failed.
  if (!ok) {
    std::cout << "FAIL\n";
    return 1;
  }

  const auto solved = mincut::fm(pairs, start, none);
  const auto stuck = mincut::fm(pairs, start, Vector<bool>(4, true));
  ok = check(solved.cut == 0 && solved.changed && stuck.cut == 2 &&
                 !stuck.changed && stuck.side == start,
             "fm on the example") &&
       ok;

  bool fm_ok = true;
  int total_cut = 0, total_best = 0;
  for (int i = 0; i < 1000; ++i) {
    const Problem problem = random_problem(random);
    const auto result = mincut::fm(problem.graph, problem.side, problem.locked);
    const int gain = cut_of(problem.graph, problem.side) -
                     static_cast<int>(result.cut);
    const auto again = mincut::fm(problem.graph, result.side, problem.locked);
    const int best = best_cut(problem);
    fm_ok = fm_ok && valid_change(problem, result.side, gain) &&
            result.changed == (gain > 0) && !again.changed &&
            again.side == result.side && static_cast<int>(result.cut) >= best;
    total_cut += static_cast<int>(result.cut);
    total_best += best;
  }
  ok = check(fm_ok, "fm on random graphs") && ok;
  // FM does not always find the best division, but it must stay close to it.
  ok = check(total_cut * 100 <= total_best * 105, "fm close to the best cut") &&
       ok;

  ok = check(throws_invalid(pairs, {L, R}, none) &&
                 throws_invalid(pairs, start, {false}),
             "invalid arguments") &&
       ok;
  std::cout << (ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
}
