#pragma once

#include <string>
#include <utility>

#include "core/OperatorGraph.hpp"
#include "core/Placement.hpp"
#include "core/Topology.hpp"
#include "core/Types.hpp"

namespace test_helpers
{

using namespace offline;

inline NodeSpec stableNode(NodeId id, Cost cost = 1.0, Resource compute = 10, Resource memory = 1024)
{
    return NodeSpec{
        .id = id,
        .name = "stable-" + std::to_string(id),
        .kind = NodeKind::STABLE,
        .compute = compute,
        .memory = memory,
        .cost = cost};
}

inline NodeSpec temporaryNode(NodeId id, Cost cost = 0.1, Resource compute = 10, Resource memory = 1024)
{
    return NodeSpec{
        .id = id,
        .name = "temporary-" + std::to_string(id),
        .kind = NodeKind::TEMPORARY,
        .compute = compute,
        .memory = memory,
        .cost = cost};
}

inline void link(Topology& topology, NodeId from, NodeId to)
{
    topology.addLink(from, to);
}

inline PlacementInput makeInput(
    OperatorGraph graph, Topology topology, Weight beta = 0.5, Weight hopDecay = 0.5)
{
    return PlacementInput{std::move(graph), std::move(topology), beta, hopDecay};
}

inline OperatorGraph chain(
    NodeId sourceHost, NodeId sinkHost, Demand demand = Demand{.compute = 1, .memory = 0})
{
    OperatorGraph graph;
    graph.addOperator(1, demand);
    graph.addOperator(2, demand);
    graph.addOperator(3, demand);
    graph.addEdge(1, 2);
    graph.addEdge(2, 3);
    graph.pin(1, sourceHost);
    graph.pin(3, sinkHost);
    return graph;
}

}
