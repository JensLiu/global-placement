#include "database/module_registry.h"
#include "database/odb_access.h"
#include "odb/db.h"

#include <string>
#include <unordered_set>
#include <utility>

namespace database {
auto OpenDbAccess::include_net(const odb::dbNet *net) -> bool {
  switch (net->getSigType().getValue()) {
  case odb::dbSigType::POWER:
  case odb::dbSigType::GROUND:
  case odb::dbSigType::CLOCK:
  case odb::dbSigType::RESET:
    return false;
  default:
    break;
  }
  const auto name = net->getName();
  // Apply the original threshold before grouping pins or adding IO anchors.
  return name != "clk_i" && name != "rst_i" && net->getITerms().size() <= 1000;
}

void ModuleRegistry::collect(odb::dbBlock *block, IoMode io_mode) {
  if (!block) {
    throw std::invalid_argument("ModuleRegistry::collect: null block");
  }

  ModuleRegistry next;
  next.block__ = block;
  next.core__ = ModuleBBox::from_rect(block->getCoreArea());

  // All placement rows must repeat the same site template.
  std::unordered_set<std::string> sites;
  for (auto *row : block->getRows()) {
    sites.insert(row->getSite()->getName());
  }
  if (sites.empty())
    throw std::runtime_error("Placement requires at least one row");
  if (sites.size() != 1)
    throw std::runtime_error("Multiple placement site templates are not supported");

  const auto instances = block->getInsts();
  next.modules__.reserve(instances.size() + (io_mode == IoMode::FIXED
                                                 ? block->getBTerms().size()
                                                 : 0));
  next.inst_to_id__.reserve(instances.size());

  const auto add_instance = [&](odb::dbInst *inst) {
    const auto id = next.modules__.size();
    next.inst_to_id__.emplace(inst, id);
    next.modules__.push_back(ModuleRef(id, inst));
  };

  std::vector<odb::dbInst *> fixed;
  for (auto *inst : instances) {
    switch (inst->getPlacementStatus()) {
    case odb::dbPlacementStatus::FIRM:
    case odb::dbPlacementStatus::COVER:
    case odb::dbPlacementStatus::LOCKED:
      fixed.push_back(inst);
      break;
    case odb::dbPlacementStatus::SUGGESTED:
    case odb::dbPlacementStatus::PLACED:
    case odb::dbPlacementStatus::UNPLACED:
    case odb::dbPlacementStatus::NONE:
      add_instance(inst);
      break;
    default:
      throw std::runtime_error("Unsupported instance placement status");
    }
  }
  next.fixed_module_id_start__ = next.modules__.size();
  for (auto *inst : fixed) {
    add_instance(inst);
  }

  if (io_mode == IoMode::FIXED) {
    for (auto *term : block->getBTerms()) {
      auto *net = term->getNet();
      if (!net || net->getSigType().isSupply() || term->getBPins().size() != 1)
        continue;
      const auto id = next.modules__.size();
      next.bterm_to_id__.emplace(term, id);
      next.modules__.push_back(ModuleRef(id, term));
    }
  }

  next.collect_nets__(io_mode);
  next.collected__ = true;
  *this = std::move(next);
}

void ModuleRegistry::collect_nets__(IoMode io_mode) {
  nets__.reserve(block__->getNets().size());
  for (auto *net : block__->getNets()) {
    if (!OpenDbAccess::include_net(net)) {
      continue;
    }
    std::vector<PinRef> pins;
    pins.reserve(net->getITerms().size() +
                 (io_mode == IoMode::FIXED ? net->getBTerms().size() : 0));
    for (auto *term : net->getITerms()) {
      const auto &owner = modules__.at(inst_to_id__.at(term->getInst()));
      int px, py;
      if (!term->getAvgXY(&px, &py))
        throw std::runtime_error("Missing ITerm geometry on net " +
                                 net->getName());
      const auto [x, y] = owner.get_xy();
      pins.push_back(PinRef(owner, px - x, py - y));
    }
    if (io_mode == IoMode::FIXED) {
      for (auto *term : net->getBTerms()) {
        const auto it = bterm_to_id__.find(term);
        if (it == bterm_to_id__.end())
          throw std::runtime_error("Expected a single BPin for fixed IO " +
                                   term->getName() + " on net " +
                                   net->getName());
        pins.push_back(PinRef(modules__[it->second], 0, 0));
      }
    }
    nets__.push_back(NetRef(nets__.size(), net->getWeight(), std::move(pins)));
  }
}
} // namespace database
