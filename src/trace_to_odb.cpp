// Rebuild a run's global placement ODB from its trace, without re-running the
// placer. The final `post_solve` frame of iterations.jsonl holds exactly the
// solved centres that `odb_hello --write-db` writes back (the solver loop
// always ends with a solve, and boost::json serialises doubles losslessly),
// so `make run` followed by this tool equals `odb_hello --write-db`.

#include <boost/json.hpp>

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "database/module_id.h"
#include "database/writeback.h"
#include "odb/db.h"
#include "utl/Logger.h"

namespace {
namespace fs = std::filesystem;
namespace json = boost::json;

auto read_text(const fs::path &path) -> std::string {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("cannot open " + path.string());
  }
  std::ostringstream text;
  text << input.rdbuf();
  return text.str();
}

auto as_double(const json::value &value) -> double {
  return value.is_double() ? value.get_double() : value.to_number<double>();
}

// The last line of iterations.jsonl; it must be the final post_solve frame.
auto final_frame(const fs::path &path) -> json::object {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("cannot open " + path.string());
  }
  std::string line, last;
  while (std::getline(input, line)) {
    if (!line.empty()) {
      last = std::move(line);
    }
  }
  if (last.empty()) {
    throw std::runtime_error(path.string() + " has no frames");
  }
  auto frame = json::parse(last).as_object();
  if (frame.at("phase").as_string() != "post_solve") {
    throw std::runtime_error(path.string() +
                             ": last frame is not post_solve (incomplete run?)");
  }
  return frame;
}
} // namespace

int main(int argc, char *argv[]) {
  if (argc != 4) {
    std::cerr << "Usage: " << argv[0] << " <design.odb> <trace_dir> <out.odb>\n"
              << "  Apply the final solved centres of a placement trace (from\n"
              << "  `make run`) to <design.odb> and write a NEW <out.odb>,\n"
              << "  identical to `odb_hello <design.odb> --write-db <out.odb>`.\n";
    return 1;
  }
  const std::string input_db = argv[1];
  const fs::path trace = argv[2];
  const std::string output_db = argv[3];
  try {
    const auto design = json::parse(read_text(trace / "design.json")).as_object();
    if (design.at("schema").as_string() != "global-placement.gordian-trace" ||
        design.at("version").to_number<int>() < 3) {
      throw std::runtime_error("unsupported trace schema (need version >= 3)");
    }
    const auto frame = final_frame(trace / "iterations.jsonl");

    std::ifstream input(input_db, std::ios::binary);
    if (!input) {
      throw std::runtime_error("cannot open " + input_db);
    }
    input.exceptions(std::ios::failbit | std::ios::badbit);
    utl::Logger logger;
    std::unique_ptr<odb::dbDatabase, decltype(&odb::dbDatabase::destroy)>
        database(odb::dbDatabase::create(), &odb::dbDatabase::destroy);
    database->setLogger(&logger);
    database->read(input);
    auto *chip = database->getChip();
    auto *block = chip ? chip->getBlock() : nullptr;
    if (!block) {
      throw std::runtime_error("ODB has no top-level design block");
    }
    if (design.at("design").as_string() != block->getName()) {
      throw std::runtime_error("trace is for design '" +
                               std::string(design.at("design").as_string()) +
                               "', ODB block is '" + block->getName() + "'");
    }

    // Final solved centres, by module ID.
    std::unordered_map<database::ModuleId, std::pair<double, double>> solved;
    for (const auto &entry : frame.at("modules").as_array()) {
      const auto &module = entry.as_object();
      solved[module.at("id").to_number<database::ModuleId>()] = {
          as_double(module.at("x")), as_double(module.at("y"))};
    }

    // Map movable trace modules to instances by name. The initial centre in
    // design.json must equal the instance's bbox centre in this ODB, which
    // guards against applying a trace to a different input placement.
    std::size_t n_insts = 0, n_moved = 0;
    for (const auto &entry : design.at("modules").as_array()) {
      const auto &module = entry.as_object();
      const auto kind = module.at("kind").as_string();
      if (kind == "io") {
        continue;
      }
      ++n_insts;
      const std::string name(module.at("name").as_string());
      auto *inst = block->findInst(name.c_str());
      if (!inst) {
        throw std::runtime_error("instance " + name + " not in ODB");
      }
      const auto &initial = module.at("initial_centre").as_array();
      const auto box = inst->getBBox()->getBox();
      if (std::abs(as_double(initial[0]) - 0.5 * (box.xMin() + box.xMax())) > 0.5 ||
          std::abs(as_double(initial[1]) - 0.5 * (box.yMin() + box.yMax())) > 0.5) {
        throw std::runtime_error("instance " + name +
                                 " starts elsewhere than in the trace; "
                                 "was the run made from a different ODB?");
      }
      if (kind != "movable") {
        continue;
      }
      const auto id = module.at("id").to_number<database::ModuleId>();
      const auto found = solved.find(id);
      if (found == solved.end()) {
        throw std::runtime_error("final frame lacks module " + name);
      }
      database::place_inst_centre(inst, found->second.first, found->second.second);
      ++n_moved;
    }
    if (n_insts != block->getInsts().size()) {
      throw std::runtime_error("trace has " + std::to_string(n_insts) +
                               " instances, ODB has " +
                               std::to_string(block->getInsts().size()));
    }
    database::write_new_db(*database, output_db);
    std::cout << "Wrote global placement (" << n_moved << " movable instances, frame "
              << frame.at("frame").to_number<long>() << ") to " << output_db
              << std::endl;
  } catch (const std::exception &error) {
    std::cerr << "trace_to_odb: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
