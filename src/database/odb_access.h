#pragma once

#include "database/module_registry.h"

namespace database {

// OpenDB-specific access for extraction, tracing and the independent audit.
// Solvers only need the placement snapshot in module_registry.h.
class OpenDbAccess {
public:
  static auto block(const ModuleRegistry &registry) -> odb::dbBlock * {
    return registry.block__;
  }
  static auto include_net(const odb::dbNet *net) -> bool;
};

} // namespace database
