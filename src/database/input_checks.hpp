#pragma once

#include <iostream>
#include <map>
#include <odb/db.h>
#include <odb/dbSet.h>
#include <string>

// What the placers accept as input, shared by GORDIAN and min-cut.
namespace database {

inline auto disallow_multiple_site_template(odb::dbBlock *block) -> bool {
  std::map<std::string, int> sites;
  for (const auto row : block->getRows()) {
    ++sites[row->getSite()->getName()];
  }
  const bool single_template = sites.size() == 1;
  if (!single_template) {
    std::cout << "Input is not single template\n";
  }
  return single_template;
}

inline auto input_validity_checker__(odb::dbBlock *block) -> bool {
  return disallow_multiple_site_template(block);
}

// The net filter of the placers. The tracer's metrics use it too, to report on
// exactly the nets that are placed.
inline auto include_net__(const odb::dbNet *net) -> bool {
  switch (net->getSigType().getValue()) {
  case odb::dbSigType::POWER:
  case odb::dbSigType::GROUND:
  case odb::dbSigType::CLOCK:
  case odb::dbSigType::RESET:
    return false;
  default:
    break;
  }
  const std::string name = net->getName();
  return name != "clk_i" && name != "rst_i" &&
         net->getITerms().size() <= 1000;
}
} // namespace database
