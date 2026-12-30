#pragma once

#include "commmon.h"
#include "database/module_registry.hpp"
#include "database/pin_ref.hpp"
#include "gordian/global_parameter_builder.hpp"
#include "mincut/hypergraph.hpp"
#include <odb/db.h>
#include <stdexcept>
namespace mincut {
struct Netlist {
  Hypergraph graph;
  Vector<Vector<Pair<double>>> fixed_pins; // for each net its fixed positions
};

inline auto build_netlist(odb::dbBlock *block,
                          const gordian::ModuleRegistry &registry) -> Netlist {
  Netlist res{Hypergraph(registry.n_movable_modules()), {}};
  for (auto *net : block->getNets()) {
    if (!gordian::GlobalParameterBuilder::include_net__(net))
      continue;
    Vector<std::size_t> cells;
    Vector<Pair<double>> pins;
    for (auto *iterm : net->getITerms()) {
      const auto *module = registry.from_inst(iterm->getInst());
      if (registry.is_movable(module->get_id()))
        cells.push_back(module->get_id());
      else
        pins.push_back(gordian::PinRef::from_iterm(iterm, *module).get_xy());
    }
    for (auto *bterm : net->getBTerms()) {
      try {
        const auto *module = registry.from_bterm(bterm);
        pins.push_back(gordian::PinRef::from_bterm(bterm, *module).get_xy());
      } catch (const std::out_of_range &) {
        continue;
      }
    }
    // net i of the graph has its fixed pins in fixed_pins[i]
    res.graph.add_net(cells);
    res.fixed_pins.push_back(pins);
  }
  return res;
}
} // namespace mincut
