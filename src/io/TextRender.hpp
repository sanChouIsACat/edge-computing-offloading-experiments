#pragma once

#include <string>

#include "core/OperatorGraph.hpp"
#include "core/Placement.hpp"
#include "core/Topology.hpp"

namespace offline
{

/// Renders the physical topology using the convention from `离线实验详细安排.md`:
///   cloud_1[内存：32G，CPU核心数量：16，运营成本：1元/秒]
/// and one `from -> to` line per directed link. Undirected links appear once per direction.
[[nodiscard]] std::string renderTopology(const Topology& topology);

/// Renders the execution graph:
///   node_1{需求内存：1G，需求核心：1}
/// and one `node_a -> node_b` line per data-flow edge.
[[nodiscard]] std::string renderGraph(const OperatorGraph& graph);

/// Renders a placement as `node_<operator> -> <topology node name>` lines, sorted by operator id.
[[nodiscard]] std::string renderPlacement(const OperatorGraph& graph, const Topology& topology, const Placement& placement);

}
