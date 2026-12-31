// Experimental full-batch control: compare positive fixed and increasing
// overlap weights, keeping the initial layout and update budget identical.
#include "database/writeback.h"
#include "gordian/solver.hpp"
#include "odb/db.h"
#include "rbsm/density_field.hpp"
#include "rbsm/solver.hpp"
#include "utl/Logger.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using database::ModuleRegistry;

// Both solvers use GP_TRACE_DIR. Reserve it for the trial, whose input frame
// is the exact GORDIAN result. Keep solver diagnostics out of the CSV stream.
void start_from_gordian(ModuleRegistry &registry) {
  const char *directory = std::getenv("GP_TRACE_DIR");
  const std::string saved = directory ? directory : "";
  if (!saved.empty() && unsetenv("GP_TRACE_DIR") != 0)
    throw std::runtime_error("Cannot suspend placement tracing");
  auto *output = std::cout.rdbuf(std::cerr.rdbuf());
  try {
    gordian::Solver(registry).run();
  } catch (...) {
    std::cout.rdbuf(output);
    if (!saved.empty()) setenv("GP_TRACE_DIR", saved.c_str(), 1);
    throw;
  }
  std::cout.rdbuf(output);
  if (!saved.empty() && setenv("GP_TRACE_DIR", saved.c_str(), 1) != 0)
    throw std::runtime_error("Cannot restore placement tracing");
}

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

void report(const ModuleRegistry &registry, double hpwl, double dbu,
            double density_strength) {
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
            << (total > 0 ? 100 * area / total : 0) << ',' << outside << ','
            << density_strength << '\n';
}
} // namespace

int main(int argc, char **argv) try {
  std::string output_db;
  if (argc >= 3 && std::string_view(argv[argc - 2]) == "--write-db") {
    output_db = argv[argc - 1];
    argc -= 2;
    if (output_db.empty()) throw std::invalid_argument("Missing output path");
  }
  double strength = 0;
  if (argc >= 3 && std::string_view(argv[argc - 2]) == "--density") {
    const std::string text = argv[argc - 1];
    size_t consumed = 0;
    strength = std::stod(text, &consumed);
    if (consumed != text.size() || !std::isfinite(strength) || strength < 0)
      throw std::invalid_argument("Density strength must be finite and nonnegative");
    argc -= 2;
  }
  if (argc != 7 && argc != 8) {
    std::cerr << "Usage: rbsm_trial design.odb rate alpha gamma_start gamma_end "
                 "outer_steps [seed|--gordian] [--density strength] [--write-db out.odb]\n";
    return 1;
  }
  const double rate = std::stod(argv[2]), alpha = std::stod(argv[3]);
  const double start = std::stod(argv[4]), end = std::stod(argv[5]);
  const int steps = std::stoi(argv[6]);
  const bool from_gordian = argc == 8 && std::string_view(argv[7]) == "--gordian";
  unsigned seed = 67;
  if (argc == 8 && !from_gordian) {
    const std::string_view text = argv[7];
    const auto *last = text.data() + text.size();
    const auto [ptr, error] = std::from_chars(text.data(), last, seed);
    if (error != std::errc{} || ptr != last)
      throw std::invalid_argument("Expected an unsigned integer seed");
  }
  if (steps < 0 || (steps == 0 && !from_gordian))
    throw std::invalid_argument("Zero steps is only for the GORDIAN control");
  if (!(rate > 0 && start > 0 && end > 0) ||
      !std::isfinite(rate + start + end))
    throw std::invalid_argument("Expected finite positive rate and weights");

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
  if (from_gordian) {
    start_from_gordian(registry);
  } else {
    solver.random_initialise(seed);
  }
  std::optional<rbsm::DensityField> field;
  if (strength > 0 && steps > 0)
    field.emplace(registry, 7.0 * block->getDbUnitsPerMicron());
  gordian::tracer::Tracer trace;
  trace.sample_rbsm(registry, 0, "input");
  for (int k = 0; k < steps; ++k) {
    const double progress = steps == 1 ? 0 : double(k) / (steps - 1);
    const double lr = rate * (1 + std::cos(std::numbers::pi * std::max(0, k - 1) / steps)) / 2;
    const double gamma = start * std::pow(end / start, progress);
    if (field) field->update(registry);
    for (int inner = 0; inner < 25; ++inner) {
      auto wire = solver.hpwl_subpass();
      solver.add_mean_field(wire);
      if (field) {
        for (const auto &module : registry.movable_modules()) {
          const auto [gx, gy] = field->gradient(module.get_x(), module.get_y());
          wire.dx[module.get_id()] += strength * gx;
          wire.dy[module.get_id()] += strength * gy;
        }
      }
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
            << steps << ',' << (from_gordian ? "gordian" : std::to_string(seed))
            << ',';
  report(registry, solver.hpwl_subpass().val, block->getDbUnitsPerMicron(),
         strength);
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
