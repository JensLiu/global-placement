#include <cmath>
#include <exception>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "database/writeback.h"
#include "gordian/solver.hpp"
#include "odb/db.h"
#include "rbsm/solver.hpp"
#include "utl/Logger.h"

int main(int argc, char *argv[]) {
  const auto usage = [&](std::ostream &out) {
    out << "Usage: " << argv[0]
        << " <design.odb> [--io-mode fixed|skip] [--write-db <out.odb>]\n"
        << "  fixed (default): use positioned IOs as fixed anchors\n"
        << "  skip: omit IO endpoints for preliminary cell placement\n"
        << "  --write-db: write the final global placement to a NEW ODB file\n"
        << "              (the input file is never modified)\n";
  };
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    usage(std::cout);
    return 0;
  }
  if (argc < 2 || argc % 2 != 0) {
    usage(std::cerr);
    return 1;
  }
  auto io_mode = database::IoMode::FIXED;
  std::string output_db;
  for (int i = 2; i + 1 < argc; i += 2) {
    const std::string_view flag(argv[i]);
    const std::string_view value(argv[i + 1]);
    if (flag == "--io-mode" && (value == "fixed" || value == "skip")) {
      io_mode =
          value == "fixed" ? database::IoMode::FIXED : database::IoMode::SKIP;
    } else if (flag == "--write-db" && !value.empty()) {
      output_db = value;
    } else {
      usage(std::cerr);
      return 1;
    }
  }

  try {
    std::ifstream input(argv[1], std::ios::binary);
    if (!input) {
      throw std::runtime_error("Cannot open ODB file");
    }
    input.exceptions(std::ios::failbit | std::ios::badbit);

    utl::Logger logger;
    std::unique_ptr<odb::dbDatabase, decltype(&odb::dbDatabase::destroy)>
        database(odb::dbDatabase::create(), &odb::dbDatabase::destroy);
    // auto *database = odb::dbDatabase::create();
    database->setLogger(&logger);
    database->read(input);

    auto *chip = database->getChip();
    auto *block = chip ? chip->getBlock() : nullptr;
    if (!block) {
      throw std::runtime_error("ODB has no top-level design block");
    }

    database::ModuleRegistry registry;
    registry.collect(block, io_mode);
#ifdef GORDIAN
    gordian::Solver gordian(registry);
    gordian.run();
#endif
#ifdef RBSM
    rbsm::Solver rbsm(registry);
    rbsm.run();
#endif

    if (!output_db.empty()) {
      // Writeback: move each movable instance so its bbox centre lands on the
      // solved centre (orientation unchanged). Fixed instances and IOs stay.
      for (auto *inst : block->getInsts()) {
        const auto id = registry.from_inst(inst)->get_id();
        if (!registry.is_movable(id)) {
          continue;
        }
        const auto [x, y] = registry.at(id)->get_xy();
        database::place_inst_centre(inst, x, y);
      }
      database::write_new_db(*database, output_db);
      std::cout << "Wrote global placement to " << output_db << std::endl;
    }

  } catch (const std::exception &error) {
    std::cerr << "Error reading " << argv[1] << ": " << error.what() << '\n';
    return 1;
  }
  return 0;
}
