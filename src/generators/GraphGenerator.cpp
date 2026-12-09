#include "generators/GraphGenerator.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/Specs.hpp"
#include "generators/Feasibility.hpp"

namespace offline
{
namespace
{

const Demand& sampleDemand(const SpecSheet& specs, std::mt19937_64& rng)
{
    return specs.operatorSpecs[static_cast<std::size_t>(rng() % specs.operatorSpecs.size())].demand;
}

std::uint64_t attemptSeed(std::uint64_t base, std::uint32_t attempt)
{
    /// splitmix64-style mixing so that adjacent attempts do not produce correlated samples.
    std::uint64_t value = base + (static_cast<std::uint64_t>(attempt) + 1) * 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

void buildChain(
    OperatorGraph& graph,
    const std::vector<OperatorId>& sources,
    const std::vector<OperatorId>& body,
    OperatorId sink)
{
    for (const auto source : sources)
    {
        graph.addEdge(source, body.front());
    }
    for (std::size_t index = 0; index + 1 < body.size(); ++index)
    {
        graph.addEdge(body[index], body[index + 1]);
    }
    graph.addEdge(body.back(), sink);
}

void buildBus(
    OperatorGraph& graph,
    const std::vector<OperatorId>& sources,
    const std::vector<OperatorId>& body,
    OperatorId sink)
{
    for (std::size_t index = 0; index + 1 < body.size(); ++index)
    {
        graph.addEdge(body[index], body[index + 1]);
    }
    graph.addEdge(body.back(), sink);

    for (std::size_t index = 0; index < sources.size(); ++index)
    {
        const auto tap = static_cast<std::size_t>(
            (static_cast<std::uint64_t>(index) * body.size()) / sources.size());
        graph.addEdge(sources[index], body[std::min(tap, body.size() - 1)]);
    }
}

void buildStar(
    OperatorGraph& graph,
    const std::vector<OperatorId>& sources,
    const std::vector<OperatorId>& body,
    OperatorId sink)
{
    const auto centre = body.front();
    for (const auto source : sources)
    {
        graph.addEdge(source, centre);
    }
    for (std::size_t index = 1; index < body.size(); ++index)
    {
        graph.addEdge(centre, body[index]);
        graph.addEdge(body[index], sink);
    }
    graph.addEdge(centre, sink);
}

void buildLayered(
    OperatorGraph& graph,
    const std::vector<OperatorId>& sources,
    const std::vector<OperatorId>& body,
    OperatorId sink,
    std::uint32_t maxFanout,
    std::mt19937_64& rng)
{
    const auto bodyCount = body.size();
    const auto requestedLevels = static_cast<std::size_t>(std::ceil(std::sqrt(static_cast<double>(bodyCount + sources.size() + 1))));
    const auto levelCount = std::max<std::size_t>(1, std::min(bodyCount, requestedLevels));

    std::vector<std::vector<OperatorId>> levels(levelCount);
    for (std::size_t index = 0; index < bodyCount; ++index)
    {
        const auto level = std::min(levelCount - 1, index * levelCount / std::max<std::size_t>(1, bodyCount));
        levels[level].push_back(body[index]);
    }

    /// Every level-1 node needs a source parent and every source needs at least one outgoing edge. The two loops
    /// intentionally overlap; OperatorGraph::finalize() deduplicates the edges.
    for (std::size_t index = 0; index < sources.size(); ++index)
    {
        graph.addEdge(sources[index], levels.front()[index % levels.front().size()]);
    }
    for (std::size_t index = 0; index < levels.front().size(); ++index)
    {
        graph.addEdge(sources[index % sources.size()], levels.front()[index]);
    }

    const auto fanoutLimit = std::max<std::uint32_t>(1, maxFanout);
    for (std::size_t level = 0; level + 1 < levels.size(); ++level)
    {
        /// Guarantee an incoming edge for every child.
        for (const auto child : levels[level + 1])
        {
            const auto parent = levels[level][static_cast<std::size_t>(rng() % levels[level].size())];
            graph.addEdge(parent, child);
        }
        /// Guarantee at least one outgoing edge per parent and add some fan-out.
        for (const auto parent : levels[level])
        {
            const auto fanout = 1 + static_cast<std::uint32_t>(rng() % fanoutLimit);
            for (std::uint32_t index = 0; index < fanout; ++index)
            {
                const auto child = levels[level + 1][static_cast<std::size_t>(rng() % levels[level + 1].size())];
                graph.addEdge(parent, child);
            }
        }
    }

    for (const auto last : levels.back())
    {
        graph.addEdge(last, sink);
    }
}

GraphInstance attemptOnce(
    const GraphConfig& config, const TopologyLayout& layout, const SpecSheet& specs, std::uint64_t seed)
{
    std::mt19937_64 rng(seed);

    const auto sourceCount = config.sources;
    const auto sink = static_cast<OperatorId>(config.nodes);
    std::vector<OperatorId> sources;
    sources.reserve(sourceCount);
    for (std::uint32_t index = 1; index <= sourceCount; ++index)
    {
        sources.push_back(static_cast<OperatorId>(index));
    }
    std::vector<OperatorId> body;
    body.reserve(config.nodes - sourceCount - 1);
    for (std::uint32_t id = sourceCount + 1; id < config.nodes; ++id)
    {
        body.push_back(static_cast<OperatorId>(id));
    }

    OperatorGraph graph;
    for (const auto source : sources)
    {
        graph.addOperator(source, sampleDemand(specs, rng));
        graph.pin(source, layout.chargerId(static_cast<std::uint32_t>(source)));
    }
    for (const auto id : body)
    {
        graph.addOperator(id, sampleDemand(specs, rng));
    }
    graph.addOperator(sink, sampleDemand(specs, rng));
    graph.pin(sink, layout.cloudId(config.sinkCloud));

    switch (config.mode)
    {
    case GraphMode::CHAIN:
        buildChain(graph, sources, body, sink);
        break;
    case GraphMode::STAR:
        buildStar(graph, sources, body, sink);
        break;
    case GraphMode::BUS:
        buildBus(graph, sources, body, sink);
        break;
    case GraphMode::LAYERED:
        buildLayered(graph, sources, body, sink, config.maxFanout, rng);
        break;
    }

    graph.finalize();
    return GraphInstance{.graph = std::move(graph), .sources = sourceCount, .sinkCloud = config.sinkCloud};
}

}

GraphInstance generateGraph(
    const GraphConfig& config, const Topology& topology, const TopologyLayout& layout, const SpecSheet& specs)
{
    if (config.sources == 0)
    {
        throw std::invalid_argument("graph: sources must be positive");
    }
    if (config.nodes < config.sources + 2)
    {
        throw std::invalid_argument("graph: nodes must be at least sources + 2 (at least one body operator)");
    }
    if (config.sources > layout.chargerCount)
    {
        throw std::invalid_argument("graph: more sources than charging stations");
    }
    if (config.sinkCloud == 0 || config.sinkCloud > layout.cloudCount)
    {
        throw std::invalid_argument("graph: sinkCloud is out of range");
    }
    if (specs.operatorSpecs.empty())
    {
        throw std::invalid_argument("graph: no operator demand templates");
    }
    if (!topology.finalized())
    {
        throw std::invalid_argument("graph: topology must be finalized");
    }
    if (topology.nodes().size() != layout.nodeCount())
    {
        throw std::invalid_argument("graph: layout does not match the topology node count");
    }
    if (!topology.contains(layout.chargerId(config.sources)) || !topology.contains(layout.cloudId(config.sinkCloud)))
    {
        throw std::invalid_argument("graph: layout does not match the topology node ids");
    }

    std::string lastFailure;
    const auto attempts = std::max<std::uint32_t>(1, config.maxAttempts);
    for (std::uint32_t attempt = 0; attempt < attempts; ++attempt)
    {
        auto instance = attemptOnce(config, layout, specs, attemptSeed(config.seed, attempt));
        if (!config.requireFeasible || stableFirstFitFeasible(topology, instance.graph))
        {
            return instance;
        }
        lastFailure = "attempt " + std::to_string(attempt + 1) + " did not fit the stable capacity";
    }

    throw std::runtime_error(
        "graph: could not generate a feasible execution graph with nodes=" + std::to_string(config.nodes)
        + ", sources=" + std::to_string(config.sources) + " after " + std::to_string(attempts)
        + " attempts (" + lastFailure + "); reduce the node count or increase the stable capacity");
}

OperatorGraph repinGraph(
    const OperatorGraph& graph, const TopologyLayout& layout, std::uint32_t sources, std::uint32_t sinkCloud)
{
    if (sources == 0 || sources > layout.chargerCount)
    {
        throw std::invalid_argument("repin: source count is out of range");
    }
    if (sinkCloud == 0 || sinkCloud > layout.cloudCount)
    {
        throw std::invalid_argument("repin: sinkCloud is out of range");
    }

    OperatorGraph copy = graph;
    for (std::uint32_t source = 1; source <= sources; ++source)
    {
        copy.repin(static_cast<OperatorId>(source), layout.chargerId(source));
    }
    const auto sink = *std::ranges::max_element(copy.operators());
    copy.repin(sink, layout.cloudId(sinkCloud));
    return copy;
}

}
