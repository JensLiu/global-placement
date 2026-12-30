#pragma once

#include "database/core_region.hpp"
#include "database/input_checks.hpp"
#include "database/io_mode.hpp"
#include "database/module_registry.hpp"
#include "mincut/make_slot_grid.hpp"
#include "mincut/netlist.hpp"
#include "mincut/partition.hpp"
#include "mincut/quadrature.hpp"
#include "mincut/slice_bisection.hpp"
#include <odb/db.h>
#include <stdexcept>
namespace mincut {

// in which order the chip is cut
enum class CutOrder { Quadrature, SliceBisection };

class Solver {
public:
  Solver(odb::dbBlock *block, database::IoMode io_mode,
         CutOrder order = CutOrder::Quadrature,
         Partitioner partitioner = Partitioner::FM)
      : block__(block), order__(order), partitioner__(partitioner) {
    if (!database::input_validity_checker__(block))
      throw std::runtime_error("Unsupported input");
    registry__.collect(block, io_mode);
  }

  void run() {
    const std::size_t n_cells = registry__.n_movable_modules();
    const double row_height =
        (*block__->getRows().begin())->getSite()->getHeight();

    // chip area and macros
    auto chip = database::make_core_region(block__, registry__);

    auto grid = make_slot_grid(chip, n_cells, row_height);

    auto netlist = build_netlist(block__, registry__);

    auto ranges = order__ == CutOrder::Quadrature
                      ? quadrature(netlist, grid, partitioner__)
                      : slice_bisection(netlist, grid, partitioner__);
    auto cells_pos = cell_positions(ranges, grid);

    for (std::size_t cell = 0; cell < n_cells; cell++) {
      registry__.place_module(cell, cells_pos[cell].first,
                              cells_pos[cell].second);
    }
  }

  auto registry() const -> const database::ModuleRegistry & {
    return registry__;
  }

private:
  odb::dbBlock *block__;
  CutOrder order__;
  Partitioner partitioner__;
  database::ModuleRegistry registry__;
};
} // namespace mincut
