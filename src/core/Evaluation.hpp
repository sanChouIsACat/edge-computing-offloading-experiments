#pragma once

#include "core/Placement.hpp"
#include "core/Topology.hpp"

namespace offline
{

/// gamma^d(n, n'): 1 on the same node, 0 when n' is unreachable from n, and gamma^d otherwise.
[[nodiscard]] Weight localityWeight(const Topology& topology, NodeId from, NodeId to, Weight hopDecay);

/// W(o, n) = beta * sum_{n'} gamma^d(n,n') / (k_{o,n'} + 1) - (1 - beta) * F_o(o) * c_n.
/// `nodeCost` is c_n: alpha for a stable node, the reported bid for a temporary node. The caller passes the
/// cost of the operator's current node when it needs a delta.
[[nodiscard]] Score operatorScore(
    const PlacementInput& input, OperatorId id, NodeId node, Cost nodeCost, const Placement& placement);

/// Sum of operatorScore over every operator, using each operator's node cost from the topology. Throws
/// std::out_of_range if an operator is unplaced.
[[nodiscard]] Score placementScore(const PlacementInput& input, const Placement& placement);

/// Sum of F_o(o) * max_n c_n over all operators. This ignores capacity, pins and reachability: it is the
/// cost upper bound used to normalize W, not a feasible placement.
[[nodiscard]] double costUpperBound(const PlacementInput& input);

/// |E|: each downstream edge contributes at most 1 to the locality sum, so this is the locality upper bound.
[[nodiscard]] double localityUpperBound(const PlacementInput& input);

/// Affine normalization of W into [0,1]:
///   W_min = -(1-beta) * costUpperBound, W_max = beta * localityUpperBound.
/// The ranking is identical to W; 0/1 are theoretical bounds, not necessarily attainable placements.
[[nodiscard]] double normalizedPlacementScore(const PlacementInput& input, const Placement& placement);

/// Mean hop count over every edge, using the shortest directed distance. Throws std::invalid_argument when the
/// placement makes an edge unreachable.
[[nodiscard]] double averageHopDistance(const PlacementInput& input, const Placement& placement);

}
