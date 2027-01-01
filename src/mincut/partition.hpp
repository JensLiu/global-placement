#pragma once

#include "commmon.h"
#include "mincut/fm.hpp"
#include "mincut/gkl.hpp"
#include "mincut/hypergraph.hpp"
namespace mincut {

// which algorithm divides a block into two halves
enum class Partitioner { KL, FM };

inline auto partition(const Hypergraph &graph, const Vector<Side> &side,
                      const Vector<bool> &locked, Partitioner partitioner)
    -> PartitionResult {
  return partitioner == Partitioner::KL ? gkl(graph, side, locked)
                                        : fm(graph, side, locked);
}
} // namespace mincut
