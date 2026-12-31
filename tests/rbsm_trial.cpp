// Experimental full-batch control: compare positive fixed and increasing
// overlap weights, keeping the initial layout and update budget identical.
#include "database/writeback.h"
#include "odb/db.h"
#include "rbsm/solver.hpp"
#include "utl/Logger.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using database::ModuleRegistry;

// The projection replaces the boundary penalty for this experiment only.
void project(ModuleRegistry &registry) {
  const auto core = registry.core();
  for (const auto &module : registry.movable_modules()) {
    const double w = module.get_width() / 2, h = module.get_height() / 2;
    const auto [x, y] = module.get_xy();
    if (!std::isfinite(x) || !std::isfinite(y))
      throw std::runtime_error("Nonfinite trial coordinate");
    registry.place_module(module.get_id(),
                          std::clamp(x, core.xmin + w, core.xmax - w),
                          std::clamp(y, core.ymin + h, core.ymax - h));
  }
}

void report(const ModuleRegistry &registry, double hpwl, double dbu) {
  rbsm::SpatialIndex index(registry);
  index.build();
  double total = 0, area = 0;
  size_t pairs = 0, outside = 0;
  const auto core = registry.core();
  for (const auto &module : registry.modules()) {
    if (!module.is_virtual()) total += module.get_area();
  }
  for (const auto &module : registry.movable_modules()) {
    const auto i = module.get_id();
    const auto a = module.get_bbox().value();
    outside += a.xmin < core.xmin || a.ymin < core.ymin || a.xmax > core.xmax ||
               a.ymax > core.ymax;
    for (auto j : index.overlaps(i)) {
      if (j <= i) continue;
      const auto b = registry.at(j)->get_bbox().value();
      const double intersection = rbsm::intersection_area(a, b);
      pairs += intersection > 0;
      area += intersection;
    }
  }
  std::cout << hpwl / dbu << ',' << pairs << ',' << area / (dbu * dbu) << ','
            << (total > 0 ? 100 * area / total : 0) << ',' << outside << '\n';
}
} // namespace

int main(int argc, char **argv) try {
  std::string output_db;
  if (argc >= 3 && std::string_view(argv[argc - 2]) == "--write-db") {
    output_db = argv[argc - 1];
    argc -= 2;
    if (output_db.empty()) throw std::invalid_argument("Missing output path");
  }
  if (argc != 7 && argc != 8) {
    std::cerr << "Usage: rbsm_trial design.odb rate alpha gamma_start gamma_end "
                 "outer_steps [seed] [--write-db out.odb]\n";
    return 1;
  }
  const double rate = std::stod(argv[2]), alpha = std::stod(argv[3]);
  const double start = std::stod(argv[4]), end = std::stod(argv[5]);
  const int steps = std::stoi(argv[6]);
  unsigned seed = 67;
  if (argc == 8) {
    const std::string_view text = argv[7];
    const auto *last = text.data() + text.size();
    const auto [ptr, error] = std::from_chars(text.data(), last, seed);
    if (error != std::errc{} || ptr != last)
      throw std::invalid_argument("Expected an unsigned integer seed");
  }
  if (!(rate > 0 && start > 0 && end > 0 && steps > 0) ||
      !std::isfinite(rate + start + end))
    throw std::invalid_argument("Expected finite positive rate, weights and step count");

  std::ifstream input(argv[1], std::ios::binary);
  input.exceptions(std::ios::failbit | std::ios::badbit);
  utl::Logger logger;
  std::unique_ptr<odb::dbDatabase, decltype(&odb::dbDatabase::destroy)> db(
      odb::dbDatabase::create(), &odb::dbDatabase::destroy);
  db->setLogger(&logger);
  db->read(input);
  auto *chip = db->getChip();
  auto *block = chip ? chip->getBlock() : nullptr;
  if (!block) throw std::runtime_error("Missing design block");
  ModuleRegistry registry;
  registry.collect(block, database::IoMode::FIXED);
  rbsm::Solver solver(registry, alpha);
  solver.random_initialise(seed);
  gordian::tracer::Tracer trace;
  trace.sample_rbsm(registry, 0, "input");
  for (int k = 0; k < steps; ++k) {
    const double progress = steps == 1 ? 0 : double(k) / (steps - 1);
    const double lr = rate * (1 + std::cos(std::numbers::pi * std::max(0, k - 1) / steps)) / 2;
    const double gamma = start * std::pow(end / start, progress);
    for (int inner = 0; inner < 25; ++inner) {
      auto wire = solver.hpwl_subpass();
      solver.add_mean_field(wire);
      solver.update_positions(wire, lr);
      // An empty map applies the same positive weight to every pair.
      const auto overlap = solver.overlap_subpass({}, nullptr, gamma);
      solver.update_positions(overlap, lr);
      project(registry);
    }
    trace.sample_rbsm(registry, k + 1, "outer");
  }
  if (!output_db.empty()) {
    for (auto *inst : block->getInsts()) {
      const auto *module = registry.from_inst(inst);
      if (!registry.is_movable(module->get_id())) continue;
      const auto [x, y] = module->get_xy();
      database::place_inst_centre(inst, x, y);
    }
    database::write_new_db(*db, output_db);
  }
  std::cout.precision(10);
  std::cout << rate << ',' << alpha << ',' << start << ',' << end << ','
            << steps << ',' << seed << ',';
  report(registry, solver.hpwl_subpass().val, block->getDbUnitsPerMicron());
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
