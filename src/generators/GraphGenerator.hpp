#pragma once

#include <cstdint>

#include "core/OperatorGraph.hpp"
#include "core/Specs.hpp"
#include "core/Topology.hpp"
#include "generators/TopologyGenerator.hpp"

namespace offline
{

enum class GraphMode
{
    CHAIN,
    STAR,
    BUS,
    LAYERED
};

/// `nodes` is the total number of operators, including the sources and the sink. Source i is pinned to
/// charger_i; the sink is pinned to cloud_sinkCloud.
struct GraphConfig
{
    std::uint32_t nodes{10};
    GraphMode mode{GraphMode::LAYERED};
    std::uint32_t sources{1};
    std::uint32_t sinkCloud{1};
    std::uint64_t seed{1};
    /// Upper bound on the fan-out of a layered body node.
    std::uint32_t maxFanout{2};
    /// When true, retry with a new demand sample until `stableFirstFitFeasible` succeeds.
    bool requireFeasible{true};
    std::uint32_t maxAttempts{64};
    /// Experiment-level: how many independent graph samples to average per topology sample. The generator
    /// itself ignores this field.
    std::uint32_t repeats{1};
};

struct GraphInstance
{
    OperatorGraph graph;
    std::uint32_t sources{1};
    std::uint32_t sinkCloud{1};
};

/// Builds a DAG with `nodes` operators and pins. The shape is mode-specific:
///   - CHAIN:   sources -> body_1 -> ... -> body_n -> sink;
///   - BUS:     a spine body_1 -> ... -> body_n -> sink with sources tapped along the spine;
///   - STAR:    sources -> centre; centre -> every leaf and -> sink; every leaf -> sink;
///   - LAYERED: sources -> level_1 -> ... -> level_L -> sink, with 1..maxFanout forward edges per node.
/// Per-operator demands are sampled from `specs.operatorSpecs`.
///
/// Throws std::invalid_argument for an impossible configuration and std::runtime_error when `requireFeasible`
/// is set and no sampled demand vector fits the stable capacity after `maxAttempts`.
[[nodiscard]] GraphInstance generateGraph(
    const GraphConfig& config, const Topology& topology, const TopologyLayout& layout, const SpecSheet& specs);

/// Copies an execution graph and re-points source i to charger_i and the sink to cloud_sinkCloud of `layout`.
/// Edges, demands and operator ids stay unchanged. This is how the baseline experiment keeps a fixed execution
/// graph while only the topology (and therefore the node ids) changes with C.
[[nodiscard]] OperatorGraph repinGraph(
    const OperatorGraph& graph, const TopologyLayout& layout, std::uint32_t sources, std::uint32_t sinkCloud);

}
