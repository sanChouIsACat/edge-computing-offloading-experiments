#pragma once

#include "core/Placement.hpp"

namespace offline
{

/// MGPA (paper Alg. 1 + Alg. 2) on a per-operator-demand input.
///
/// Phase 1 (Alg. 1) places every operator on STABLE nodes in reverse topological order, greedily by W, with a
/// complete backtracking search over the candidate order. Pinned sources/sinks are fixed and do consume
/// capacity (the paper's capacity constraints range over all operators).
///
/// Phase 2 (Alg. 2) visits TEMPORARY nodes in ascending id order. Each temporary node computes its atomic
/// placement units (singletons and the whole preimage of a topologically equivalent stable node), scores each
/// unit by the migration delta, and solves a 2D 0/1 knapsack over (F, M) capacity. The critical-value payment
/// re-runs the same allocation for each grid bid above the reported alpha.
///
/// The result is deterministic: operator order by id, candidate nodes by (W desc, id asc), units by first
/// operator id, temporary nodes by id, and the knapsack prefers the lexicographically smallest (F, M) usage on
/// equal score.
[[nodiscard]] PlacementResult placeMGPA(const PlacementInput& input, PlacementPhaseObserver* observer = nullptr);

}
