#pragma once

#include "commmon.h"

#include "database/module_ref.h"
#include "database/module_registry.h"
#include "gordian/constraint_system.hpp"
#include "gordian/constraint_system_builder.hpp"
#include "gordian/constraint_system_solver.hpp"
#include "gordian/global_parameter_builder.hpp"
#include "gordian/region.hpp"
#include "tracer/placement_tracer.hpp"

#include <Eigen/Dense>
#include <Eigen/Sparse>

#include <iostream>
#include <stdexcept>

namespace gordian {

class Solver {

public:
  explicit Solver(database::ModuleRegistry &registry)
      : module_registry__(registry) {
    initial_partition__();
    parameters__ = GlobalParameterBuilder::build_parallel(registry);
    std::cout << "Finished building" << std::endl;
  }

  void run() {
    bool is_vertical = true;
    size_t iteration = 0;
    while (true) {
      solve_partition__();
      if (termination_condition__()) {
        std::cout << "Termination due to region size condition" << std::endl;
        break;
      } else if (iteration >= max_iterations__) {
        std::cout << "Termination due to iteration limit" << std::endl;
        break;
      }
      region_partition_advance__(is_vertical);
      is_vertical = !is_vertical;
      iteration++;
    }
  }

private:
  void initial_partition__() {
    Region region;
    for (const auto &module : module_registry__.movable_modules()) {
      region.movable_modules.push_back(&module);
    }
    const auto core = module_registry__.core();
    region.x_min = core.xmin;
    region.y_min = core.ymin;
    region.x_max = core.xmax;
    region.y_max = core.ymax;
#ifdef GORDIAN_MACRO_AWARE
    Vector<Obstacle> fixed_footprints;
    for (const auto &module : module_registry__.fixed_modules()) {
      if (const auto box = module.get_bbox())
        fixed_footprints.push_back(
            {box->xmin, box->ymin, box->xmax, box->ymax});
    }
    region.clip_obstacles_from(fixed_footprints);
#endif
    regions__ = {region};
  }

  auto termination_condition__() -> bool {
    for (const auto &region : regions__) {
      if (region.movable_modules.size() > max_modules_per_region__) {
        return false;
      }
    }
    return true;
  }

  void region_partition_advance__(const bool is_vertical) {
    Vector<Region> new_regions;
    new_regions.reserve(regions__.size() * 2);
    for (const auto &region : regions__) {
      RegionPartitioner<RegionPartitionPolicy::Naive> partitioner(region,
                                                                  is_vertical);
      partitioner.skip_when_n_modules_below(max_modules_per_region__);
      const auto partition = partitioner.partition();
      if (partition) {
        auto [left, right] = *partition;
        tracer__.record_split(region, left, right, is_vertical); // debug only
        new_regions.push_back(left);
        new_regions.push_back(right);
      } else {
        tracer__.record_unsplit(region, is_vertical); // debug only
        new_regions.push_back(region);
      }
    }
    regions__ = std::move(new_regions);
    tracer__.sample_partition(module_registry__, regions__); // debug only
  }

  void solve_partition__() {
    const auto constraint_system =
        ConstraintSystemBuilder(module_registry__, regions__, parameters__)
            .build();
    // Warm start from the current positions (the previous solve, or the
    // input placement before the first solve).
    const auto n = static_cast<Eigen::Index>(module_registry__.movable_count());
    Eigen::VectorXd x_guess(n), y_guess(n);
    for (const auto &module : module_registry__.movable_modules()) {
      const auto [mx, my] = module.get_xy();
      x_guess(static_cast<Eigen::Index>(module.get_id())) = mx;
      y_guess(static_cast<Eigen::Index>(module.get_id())) = my;
    }
    const auto [x, y] =
        ConstraintSystemSolver::solve(constraint_system, x_guess, y_guess);
    tracer__.sample(module_registry__, regions__, x, y);
    for (database::ModuleId i = 0; i < module_registry__.movable_count(); ++i) {
      module_registry__.place_module(i, x(i), y(i));
    }
  }

  // The registry must outlive the solver and all region views.
  database::ModuleRegistry &module_registry__;

  // --- algorithmic structures ---
  MovableSystem parameters__;

  Vector<Region> regions__;

  tracer::Tracer tracer__; // debug only; inactive unless GP_TRACE_DIR is set
  // -- Solver Parameters --
  size_t max_iterations__ = 20;
  size_t max_modules_per_region__ = 5;
};
} /* namespace gordian */
