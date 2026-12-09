#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#include "core/Types.hpp"

namespace offline
{

/// The physical topology T = (N, L). Links are directed; an undirected physical link must be added in both
/// directions by the caller. finalize() validates the links, builds the adjacency, and precomputes the
/// all-pairs shortest hop counts (BFS), so the placement hot path only performs table lookups.
class Topology
{
public:
    void addNode(NodeSpec node);
    void addLink(NodeId from, NodeId to);

    /// Validates links and computes the adjacency and the distance matrix. Idempotent.
    void finalize();

    [[nodiscard]] bool finalized() const { return prepared; }
    [[nodiscard]] std::span<const NodeSpec> nodes() const { return nodeList; }
    [[nodiscard]] std::span<const Link> links() const { return linkList; }

    [[nodiscard]] bool contains(NodeId id) const;
    /// Throws std::out_of_range if the node is unknown.
    [[nodiscard]] const NodeSpec& node(NodeId id) const;

    [[nodiscard]] std::span<const NodeId> outgoing(NodeId id) const;
    [[nodiscard]] std::span<const NodeId> incoming(NodeId id) const;

    /// True iff target is reachable from from in L+ (transitive closure). A node reaches itself in zero hops.
    [[nodiscard]] bool hasPath(NodeId from, NodeId to) const;
    /// The paper's d(n, n'): edges on a shortest directed path, zero for the same node. Empty when unreachable.
    [[nodiscard]] std::optional<std::uint32_t> hopDistance(NodeId from, NodeId to) const;

    /// The paper's "topologically equivalent": identical incoming and outgoing direct neighbours.
    [[nodiscard]] bool topologicallyEquivalent(NodeId lhs, NodeId rhs) const;

private:
    static constexpr std::uint32_t UNREACHABLE = std::numeric_limits<std::uint32_t>::max();

    std::vector<NodeSpec> nodeList;
    std::vector<Link> linkList;
    std::unordered_map<NodeId, std::size_t> index;
    std::vector<std::vector<NodeId>> outNeighbours;
    std::vector<std::vector<NodeId>> inNeighbours;
    /// dist[i][j] = shortest hop count, UNREACHABLE if there is no directed path.
    std::vector<std::vector<std::uint32_t>> dist;
    bool prepared{false};
};

}
