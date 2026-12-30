#include "database/module_ref.h"
#include "odb/db.h"

#include <stdexcept>

namespace database {
ModuleBBox ModuleBBox::from_rect(const odb::Rect &r) {
  return {double(r.xMin()), double(r.yMin()), double(r.xMax()),
          double(r.yMax())};
}

ModuleRef::ModuleRef(ModuleId id, odb::dbInst *inst)
    : id__(id), is_io_virt__(false), src__{.inst = inst} {
  const auto box = ModuleBBox::from_rect(inst->getBBox()->getBox());
  width__ = box.xmax - box.xmin;
  height__ = box.ymax - box.ymin;
  xy__ = {(box.xmin + box.xmax) / 2, (box.ymin + box.ymax) / 2};
}

ModuleRef::ModuleRef(ModuleId id, odb::dbBTerm *term)
    : id__(id), is_io_virt__(true), src__{.bterm = term} {
  // collect() admits only single-BPin ports.
  auto *pin = *term->getBPins().begin();
  if (!pin->getPlacementStatus().isPlaced() || pin->getBoxes().empty() ||
      pin->getBBox().isInverted())
    throw std::runtime_error("Invalid fixed IO geometry: " + term->getName());
  const auto box = ModuleBBox::from_rect(pin->getBBox());
  xy__ = {(box.xmin + box.xmax) / 2, (box.ymin + box.ymax) / 2};
}

auto ModuleRef::get_name() const -> std::string {
  return is_virtual() ? "*" + src__.bterm->getName() : src__.inst->getName();
}

auto ModuleRef::get_bbox() const -> std::optional<ModuleBBox> {
  if (is_virtual())
    return std::nullopt;
  const auto [x, y] = xy__;
  return ModuleBBox{x - width__ / 2, y - height__ / 2, x + width__ / 2,
                    y + height__ / 2};
}

// Identity ignores cached coordinates and registry-local numbering.
auto ModuleRef::operator==(const ModuleRef &other) const -> bool {
  return is_io_virt__ == other.is_io_virt__ &&
         (is_io_virt__ ? src__.bterm == other.src__.bterm
                       : src__.inst == other.src__.inst);
}

auto ModuleRef::Hash::operator()(const ModuleRef &m) const -> std::size_t {
  return m.is_virtual() ? std::hash<odb::dbBTerm *>{}(m.src__.bterm)
                        : std::hash<odb::dbInst *>{}(m.src__.inst);
}

} // namespace database
