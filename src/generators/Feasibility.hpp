#pragma once

#include "core/OperatorGraph.hpp"
#include "core/Topology.hpp"

namespace offline
{

/// A sufficient feasibility check for the initial (stable-only) placement.
///
/// Pinned operators reserve their hosts first; the remaining operators are packed by first-fit decreasing
/// (compute, then memory, then operator id) onto STABLE nodes. This ignores reachability, which is valid for the
/// fully connected topology of `离线实验详细安排.md` (every stable node reaches every other stable node). When it
/// returns true, a legal stable-only placement exists; when it returns false the instance may still be feasible,
/// so the generator retries and the experiment can fall back to `NA`.
[[nodiscard]] bool stableFirstFitFeasible(const Topology& topology, const OperatorGraph& graph);

}
