#pragma once

#include <optional>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#include "core/Types.hpp"

namespace offline
{

/// One data-flow edge. The producer's output feeds the consumer (the paper's (o, o') in E).
struct Edge
{
    OperatorId producer{INVALID_OPERATOR};
    OperatorId consumer{INVALID_OPERATOR};
};

/// The execution graph G = (O, E): a DAG with per-operator demand and optional source/sink pins.
///
/// Insertion order is irrelevant: reverseTopologicalOrder() uses a min-heap keyed by operator id, so the
/// placement is deterministic even when the caller adds the operators in a different order.
class OperatorGraph
{
public:
    void addOperator(OperatorId id, Demand demand = Demand{.compute = 1, .memory = 0});
    void addEdge(OperatorId producer, OperatorId consumer);
    void pin(OperatorId id, NodeId host);

    /// Re-points a pin after finalize(). Edges and the reverse topological order are unchanged, so the
    /// experiment can keep one execution-graph structure while the topology (and therefore the node ids) changes.
    void repin(OperatorId id, NodeId host);

    /// Validates the edges and computes the reverse topological order. Idempotent.
    void finalize();

    [[nodiscard]] bool finalized() const { return prepared; }
    [[nodiscard]] std::span<const OperatorId> operators() const { return operatorIds; }
    [[nodiscard]] std::span<const Edge> edges() const { return edgeList; }

    [[nodiscard]] bool contains(OperatorId id) const;
    /// Throws std::out_of_range if the operator is unknown.
    [[nodiscard]] const Demand& demandOf(OperatorId id) const;

    [[nodiscard]] std::span<const OperatorId> consumersOf(OperatorId id) const;
    [[nodiscard]] std::span<const OperatorId> producersOf(OperatorId id) const;

    [[nodiscard]] bool isPinned(OperatorId id) const;
    [[nodiscard]] std::optional<NodeId> pinnedHostOf(OperatorId id) const;

    /// Sink-first order: every consumer appears before its producers, as required by Alg. 1.
    [[nodiscard]] std::span<const OperatorId> reverseTopologicalOrder() const;

private:
    std::vector<OperatorId> operatorIds;
    std::vector<Demand> demands;
    std::unordered_map<OperatorId, std::size_t> index;
    std::vector<Edge> edgeList;
    std::unordered_map<OperatorId, std::vector<OperatorId>> consumers;
    std::unordered_map<OperatorId, std::vector<OperatorId>> producers;
    std::unordered_map<OperatorId, NodeId> pinned;
    std::vector<OperatorId> reverseTopo;
    bool prepared{false};
};

}
