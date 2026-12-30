// Tests for build_netlist(): movable cells go into the graph, the positions of
// fixed pins (macros and IOs) into fixed_pins, under the same net number.
#include "database/module_registry.hpp"
#include "gordian/global_parameter_builder.hpp"
#include "mincut/netlist.hpp"
#include "utl/Logger.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <utility>

namespace {
using Point = Pair<double>;

auto check(bool ok, const std::string &name) -> bool {
  if (!ok) {
    std::cout << "failed: " << name << '\n';
  }
  return ok;
}

// Compares positions in any order.
auto same_points(Vector<Point> actual, Vector<Point> expected) -> bool {
  std::sort(actual.begin(), actual.end());
  std::sort(expected.begin(), expected.end());
  return std::equal(actual.begin(), actual.end(), expected.begin(),
                    expected.end(), [](const Point &a, const Point &b) {
                      return std::abs(a.first - b.first) < 1e-9 &&
                             std::abs(a.second - b.second) < 1e-9;
                    });
}

struct Expected {
  Vector<odb::dbInst *> cells;
  Vector<Point> pins;
};

// Checks every net of the block. Nets missing from `expected` must be skipped,
// so they take no number.
auto matches(odb::dbBlock *block, database::IoMode mode,
             const std::map<std::string, Expected> &expected) -> bool {
  database::ModuleRegistry registry;
  registry.collect(block, mode);
  const auto netlist = mincut::build_netlist(block, registry);
  if (netlist.graph.n_cells() != registry.n_movable_modules() ||
      netlist.graph.n_nets() != expected.size() ||
      netlist.fixed_pins.size() != expected.size()) {
    std::cout << "wrong number of cells or nets\n";
    return false;
  }
  std::size_t number = 0;
  for (auto *net : block->getNets()) {
    const auto found = expected.find(net->getName());
    if (found == expected.end()) {
      continue;
    }
    Vector<std::size_t> cells;
    for (auto *inst : found->second.cells) {
      cells.push_back(registry.from_inst(inst)->get_id());
    }
    std::sort(cells.begin(), cells.end());
    if (netlist.graph.cells_of(number) != cells ||
        !same_points(netlist.fixed_pins[number], found->second.pins)) {
      std::cout << "wrong cells or pins in net " << net->getName() << '\n';
      return false;
    }
    ++number;
  }
  return number == expected.size();
}

auto add_net(odb::dbBlock *block, const char *name,
             const Vector<odb::dbITerm *> &iterms) -> odb::dbNet * {
  auto *net = odb::dbNet::create(block, name);
  for (auto *iterm : iterms) {
    iterm->connect(net);
  }
  return net;
}

// Adds one physical pin, a 2 x 2 square with its lower left corner at (x, y).
void add_bpin(odb::dbBTerm *io, odb::dbTechLayer *layer, int x, int y) {
  auto *pin = odb::dbBPin::create(io);
  odb::dbBox::create(pin, layer, x, y, x + 2, y + 2);
  pin->setPlacementStatus(odb::dbPlacementStatus::PLACED);
}
} // namespace

int main() {
  utl::Logger logger;
  std::unique_ptr<odb::dbDatabase, decltype(&odb::dbDatabase::destroy)> db(
      odb::dbDatabase::create(), &odb::dbDatabase::destroy);
  db->setLogger(&logger);
  auto *tech = odb::dbTech::create(db.get(), "tech");
  auto *layer =
      odb::dbTechLayer::create(tech, "metal1", odb::dbTechLayerType::ROUTING);
  auto *lib = odb::dbLib::create(db.get(), "lib", tech);
  auto *block =
      odb::dbBlock::create(odb::dbChip::create(db.get(), tech), "test");

  // A cell of 11 x 9 with pin A centred at (2, 2) and pin B at (8, 6). Neither
  // is at the cell's centre, so using the centre by mistake is noticed.
  auto *master = odb::dbMaster::create(lib, "cell");
  master->setWidth(11);
  master->setHeight(9);
  master->setType(odb::dbMasterType::CORE);
  for (const auto &[name, x, y] :
       {std::tuple{"A", 1, 1}, std::tuple{"B", 7, 5}}) {
    auto *term = odb::dbMTerm::create(master, name, odb::dbIoType::INPUT,
                                      odb::dbSigType::SIGNAL);
    odb::dbBox::create(odb::dbMPin::create(term), layer, x, y, x + 2, y + 2);
  }
  master->setFrozen();

  const auto add_inst = [&](const char *name, int x, int y,
                            odb::dbPlacementStatus status) {
    auto *inst = odb::dbInst::create(block, master, name);
    inst->setLocation(x, y);
    inst->setPlacementStatus(status);
    return inst;
  };
  const auto placed = odb::dbPlacementStatus::PLACED;
  auto *a = add_inst("a", 0, 0, placed);
  auto *macro = add_inst("macro", 30, 40, odb::dbPlacementStatus::FIRM);
  auto *b = add_inst("b", 0, 10, placed);
  auto *c = add_inst("c", 0, 20, placed);
  auto *d = add_inst("d", 0, 30, placed);
  auto *e = add_inst("e", 0, 40, placed);

  auto *signal = add_net(block, "signal",
                         {a->findITerm("A"), b->findITerm("A"),
                          macro->findITerm("B")});
  add_bpin(odb::dbBTerm::create(signal, "io"), layer, 100, 200);
  // Skipped nets in between: they must not shift the numbers of the others.
  add_net(block, "power", {d->findITerm("A")})
      ->setSigType(odb::dbSigType::POWER);
  add_net(block, "plain", {a->findITerm("B"), b->findITerm("B")});
  add_net(block, "clock", {d->findITerm("B")})
      ->setSigType(odb::dbSigType::CLOCK);
  add_net(block, "same_cell_twice",
          {c->findITerm("A"), c->findITerm("B"), macro->findITerm("A")});
  // The registry leaves out an IO with two physical pins.
  auto *split = add_net(block, "io_with_two_pins", {e->findITerm("A")});
  auto *split_io = odb::dbBTerm::create(split, "split_io");
  add_bpin(split_io, layer, 0, 300);
  add_bpin(split_io, layer, 50, 300);
  add_net(block, "empty", {});

  // The macro is at (30, 40), so its pins are at (32, 42) and (38, 46).
  std::map<std::string, Expected> expected{
      {"signal", {{a, b}, {{38, 46}, {101, 201}}}},
      {"plain", {{a, b}, {}}},
      {"same_cell_twice", {{c}, {{32, 42}}}},
      {"io_with_two_pins", {{e}, {}}},
      {"empty", {{}, {}}}};
  bool ok = check(matches(block, database::IoMode::FIXED, expected),
                  "netlist with IOs");

  expected["signal"].pins = {{38, 46}};
  ok = check(matches(block, database::IoMode::SKIP, expected),
             "netlist without IOs") && ok;

  std::cout << (ok ? "PASS\n" : "FAIL\n");
  return ok ? 0 : 1;
}
