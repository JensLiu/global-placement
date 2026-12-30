// Region splitting and centre-of-gravity targets must respect fixed macros.
#include "database/module_registry.hpp"
#include "database/region.hpp"
#include "utl/Logger.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>

namespace {
void near(double actual, double expected, const char *what) {
  if (std::abs(actual - expected) > 1e-6) {
    throw std::runtime_error(std::string(what) + ": got " +
                             std::to_string(actual) + ", expected " +
                             std::to_string(expected));
  }
}
using Partitioner =
    database::RegionPartitioner<database::RegionPartitionPolicy::Naive>;

double movable_area(const database::Region &region) {
  double total = 0;
  for (const auto *m : region.movable_modules) {
    total += m->get_area();
  }
  return total;
}

// Children tile the parent, get free area in proportion to their cell area,
// and their targets average to the parent's target.
void check_split(const database::Region &parent, const database::Region &low,
                 const database::Region &high) {
  const double free = parent.get_free_area();
  const double alpha = movable_area(low) / movable_area(parent);
  near(low.get_area() + high.get_area(), parent.get_area(), "tiling");
  near((low.get_free_area() + high.get_free_area()) / free, 1, "free area sum");
  near(low.get_free_area() / free, alpha, "free area share");
  const auto [px, py] = parent.get_centre_xy();
  const auto [lx, ly] = low.get_centre_xy();
  const auto [hx, hy] = high.get_centre_xy();
  near(alpha * lx + (1 - alpha) * hx, px, "x centre average");
  near(alpha * ly + (1 - alpha) * hy, py, "y centre average");
}
} // namespace

int main() try {
  utl::Logger logger;
  std::unique_ptr<odb::dbDatabase, decltype(&odb::dbDatabase::destroy)> db(
      odb::dbDatabase::create(), &odb::dbDatabase::destroy);
  db->setLogger(&logger);
  auto *tech = odb::dbTech::create(db.get(), "tech");
  auto *lib = odb::dbLib::create(db.get(), "lib", tech);
  auto *block = odb::dbBlock::create(odb::dbChip::create(db.get(), tech), "top");
  std::mt19937 rng(7);
  std::uniform_int_distribution<int> coordinate(0, 900);
  for (int i = 0; i < 64; ++i) {
    const auto name = std::to_string(i);
    auto *master = odb::dbMaster::create(lib, ("m" + name).c_str());
    master->setWidth(1 + i % 7);
    master->setHeight(10);
    master->setType(odb::dbMasterType::CORE);
    master->setFrozen();
    auto *inst = odb::dbInst::create(block, master, ("u" + name).c_str());
    inst->setLocation(coordinate(rng), coordinate(rng));
    inst->setPlacementStatus(odb::dbPlacementStatus::PLACED);
  }
  database::ModuleRegistry registry;
  registry.collect(block, database::IoMode::SKIP);
  database::Region root;
  root.x_min = root.y_min = 0;
  root.x_max = root.y_max = 1000;
  for (const auto &m : registry.movable_modules()) {
    root.movable_modules.push_back(&m);
  }

  // No obstacles: unchanged rectangle geometry.
  near(root.get_centre_xy().first, 500, "plain centre");
  {
    const auto split = Partitioner(root, true).partition();
    near(split->first.x_max,
         1000 * movable_area(split->first) / movable_area(root), "plain cut");
  }

  // Left half blocked: only the right half counts.
  root.clip_obstacles_from({{-50, -50, 500, 1100}});
  near(root.get_free_area(), 500 * 1000, "half free area");
  near(root.get_centre_xy().first, 750, "half centre x");
  near(root.get_centre_xy().second, 500, "half centre y");
  check_split(root, Partitioner(root, true).partition()->first,
              Partitioner(root, true).partition()->second);

  // Several macros, split all the way down in alternating directions.
  root.clip_obstacles_from({{0, 600, 300, 1000},
                            {350, 700, 600, 950},
                            {700, 0, 1000, 250},
                            {100, 100, 220, 300}});
  std::vector<database::Region> regions{root};
  for (int level = 0; level < 5; ++level) {
    std::vector<database::Region> next;
    for (const auto &region : regions) {
      const auto split = Partitioner(region, level % 2 == 0).partition();
      if (!split) {
        next.push_back(region);
        continue;
      }
      check_split(region, split->first, split->second);
      next.push_back(split->first);
      next.push_back(split->second);
    }
    regions = std::move(next);
  }

  // Fully blocked: fall back to the rectangle instead of dividing by zero.
  root.clip_obstacles_from({{0, 0, 1000, 1000}});
  near(root.get_centre_xy().first, 500, "blocked centre");
  if (!Partitioner(root, false).partition()) {
    throw std::runtime_error("blocked region was not split");
  }
  std::cout << "PASS\n";
} catch (const std::exception &error) {
  std::cerr << "FAIL: " << error.what() << '\n';
  return 1;
}
