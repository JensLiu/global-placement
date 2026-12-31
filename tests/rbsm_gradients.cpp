// Export a small design's actual unweighted C++ operators for an independent
// autograd check. No solver instrumentation or OpenDB writeback is needed.
#include "odb/db.h"
#include "rbsm/solver.hpp"
#include "utl/Logger.h"
#include <boost/json.hpp>
#include <fstream>
#include <iostream>
#include <memory>

namespace json = boost::json;

static auto values(const rbsm::Solver::PassResult &p) -> json::object {
  return {{"value", p.val},
          {"dx", json::value_from(p.dx)},
          {"dy", json::value_from(p.dy)}};
}

int main(int argc, char **argv) try {
  if (argc != 2)
    throw std::invalid_argument("Usage: rbsm_gradients gcd.odb");
  std::ifstream input(argv[1], std::ios::binary);
  input.exceptions(std::ios::failbit | std::ios::badbit);
  utl::Logger logger;
  std::unique_ptr<odb::dbDatabase, decltype(&odb::dbDatabase::destroy)> db(
      odb::dbDatabase::create(), &odb::dbDatabase::destroy);
  db->setLogger(&logger);
  db->read(input);
  auto *chip = db->getChip();
  if (!chip || !chip->getBlock())
    throw std::runtime_error("Missing design block");
  database::ModuleRegistry registry;
  registry.collect(chip->getBlock(), database::IoMode::FIXED);
  const auto n = registry.movable_count();
  if (n < 4 || registry.size() > 2000)
    throw std::invalid_argument("Use a small design for the all-pairs check");
  const auto core = registry.core();
  json::array sizes, physical, nets, states;
  for (const auto &m : registry.modules()) {
    sizes.push_back({m.get_width(), m.get_height()});
    if (!m.is_virtual())
      physical.push_back(m.get_id());
  }
  for (const auto &net : registry.nets()) {
    if (net.modules().size() < 2)
      continue;
    json::array ids;
    for (auto id : net.modules())
      ids.push_back(id);
    nets.push_back(std::move(ids));
  }
  rbsm::Solver solver(registry, 5.0);
  const auto capture = [&](const char *name) {
    json::array xy;
    for (const auto &m : registry.modules())
      xy.push_back({m.get_x(), m.get_y()});
    rbsm::Solver::PassResult mean{0, std::vector<double>(n),
                                  std::vector<double>(n)};
    solver.add_mean_field(mean);
    states.push_back(json::object{
        {"name", name},
        {"xy", std::move(xy)},
        {"wire", values(solver.hpwl_subpass())},
        {"boundary",
         values(solver.boundary_subpass(std::vector<double>(n, 1)))},
        {"pair", values(solver.overlap_subpass({}, nullptr, 1))},
        {"mean", values(mean)}});
  };
  capture("input");
  solver.random_initialise(67);
  capture("random");
  auto wire = solver.hpwl_subpass();
  solver.add_mean_field(wire);
  solver.update_positions(wire, 0.1);
  capture("after_wire_and_mean");

  solver.random_initialise(67);
  const double x = (core.xmin + core.xmax) / 2, y = (core.ymin + core.ymax) / 2;
  registry.place_module(0, x, y);
  registry.place_module(
      1, x + (registry.at(0)->get_width() + registry.at(1)->get_width()) / 2,
      y);
  registry.place_module(2, core.xmin + registry.at(2)->get_width() / 2, y);
  registry.place_module(3, x, core.ymax + 1);
  capture("contact_and_boundary");
  std::cout << json::serialize(json::object{
                   {"movable", n},
                   {"physical", std::move(physical)},
                   {"sizes", std::move(sizes)},
                   {"core", {core.xmin, core.ymin, core.xmax, core.ymax}},
                   {"nets", std::move(nets)},
                   {"states", std::move(states)}})
            << '\n';
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
