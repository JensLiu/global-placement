#pragma once

#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>

#include "odb/db.h"

namespace database {

// Move an instance so its bbox centre lands on the solved centre (x, y), in
// DBU. Orientation is unchanged. Shared by `odb_hello --write-db` and
// `trace_to_odb` so both produce identical placements.
inline void place_inst_centre(odb::dbInst *inst, const double x,
                              const double y) {
  const auto box = inst->getBBox()->getBox();
  const double cx = 0.5 * box.xMin() + 0.5 * box.xMax();
  const double cy = 0.5 * box.yMin() + 0.5 * box.yMax();
  const auto location = inst->getLocation();
  inst->setLocation(location.x() + static_cast<int>(std::lround(x - cx)),
                    location.y() + static_cast<int>(std::lround(y - cy)));
}

// Write the database to a NEW file; refuses to overwrite an existing one.
inline void write_new_db(odb::dbDatabase &database,
                         const std::string &output_db) {
  if (std::ifstream(output_db).good()) {
    throw std::runtime_error("refusing to overwrite existing " + output_db);
  }
  std::ofstream output(output_db, std::ios::binary);
  if (!output) {
    throw std::runtime_error("Cannot create " + output_db);
  }
  output.exceptions(std::ios::failbit | std::ios::badbit);
  database.write(output);
}

} // namespace database
