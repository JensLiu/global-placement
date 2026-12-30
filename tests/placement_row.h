#pragma once

#include "odb/db.h"

inline odb::dbSite *add_placement_row(odb::dbBlock *block, odb::dbLib *lib) {
  auto *site = odb::dbSite::create(lib, "site");
  site->setWidth(1);
  site->setHeight(10);
  odb::dbRow::create(block, "row", site, 0, 0, odb::dbOrientType::R0,
                     odb::dbRowDir::HORIZONTAL, 1000, 1);
  return site;
}
