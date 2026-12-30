#pragma once

#include "database/module_id.h"

#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace odb {
class dbInst;
class dbBTerm;
class Rect;
} // namespace odb

namespace database {

struct ModuleBBox {
  double xmin, ymin, xmax, ymax;

private:
  friend class ModuleRef;
  friend class ModuleRegistry;
  static auto from_rect(const odb::Rect &rect) -> ModuleBBox;
};

// Only the centre changes during a solve. Dimensions include the instance's
// orientation at collection time. Virtual IOs are points, not obstacles.
class ModuleRef {
public:
  auto get_id() const -> ModuleId { return id__; }
  auto get_xy() const -> std::pair<double, double> { return xy__; }
  auto get_x() const -> double { return xy__.first; }
  auto get_y() const -> double { return xy__.second; }
  auto get_width() const -> double { return width__; }
  auto get_height() const -> double { return height__; }
  auto get_area() const -> double { return width__ * height__; }
  auto is_virtual() const -> bool { return is_io_virt__; }
  auto get_name() const -> std::string;

  auto get_bbox() const -> std::optional<ModuleBBox>;

  // Identity ignores cached coordinates and registry-local numbering.
  auto operator==(const ModuleRef &other) const -> bool;

private:
  friend struct std::hash<ModuleRef>;
  struct Hash {
    auto operator()(const ModuleRef &m) const -> std::size_t;
  };

  friend class ModuleRegistry;
  ModuleRef(ModuleId id, odb::dbInst *inst);
  ModuleRef(ModuleId id, odb::dbBTerm *term);

  ModuleId id__;
  std::pair<double, double> xy__;
  double width__ = 0, height__ = 0;
  bool is_io_virt__;
  union {
    odb::dbInst *inst;
    odb::dbBTerm *bterm;
  } src__;
};

} // namespace database

namespace std {
template <> struct hash<database::ModuleRef> : database::ModuleRef::Hash {};
} // namespace std
