#include "TestFramework.hpp"

#include <algorithm>
#include <cstddef>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "TestHelpers.hpp"
#include "algorithms/mgpa/MGPAPlacement.hpp"
#include "core/Specs.hpp"
#include "generators/Feasibility.hpp"
#include "generators/GraphGenerator.hpp"
#include "generators/TopologyGenerator.hpp"
#include "io/TextRender.hpp"

using namespace offline;

namespace
{

bool containsNodeSpec(const std::vector<NodeSpecTemplate>& list, Resource compute, Resource memory)
{
    return std::ranges::any_of(
        list, [&](const NodeSpecTemplate& spec) { return spec.compute == compute && spec.memory == memory; });
}

bool containsDemand(const std::vector<OperatorSpecTemplate>& list, Demand demand)
{
    return std::ranges::any_of(
        list, [&](const OperatorSpecTemplate& spec) { return spec.demand == demand; });
}

bool hasNeighbour(std::span<const OperatorId> neighbours, OperatorId id)
{
    return std::ranges::find(neighbours, id) != neighbours.end();
}

std::set<OperatorId> reachableFrom(const OperatorGraph& graph, const std::vector<OperatorId>& starts)
{
    std::set<OperatorId> visited(starts.begin(), starts.end());
    std::vector<OperatorId> stack(starts.begin(), starts.end());
    while (!stack.empty())
    {
        const auto current = stack.back();
        stack.pop_back();
        for (const auto consumer : graph.consumersOf(current))
        {
            if (visited.insert(consumer).second)
            {
                stack.push_back(consumer);
            }
        }
    }
    return visited;
}

bool reachesSink(const OperatorGraph& graph, OperatorId start, OperatorId sink)
{
    std::set<OperatorId> visited{start};
    std::vector<OperatorId> stack{start};
    while (!stack.empty())
    {
        const auto current = stack.back();
        stack.pop_back();
        if (current == sink)
        {
            return true;
        }
        for (const auto consumer : graph.consumersOf(current))
        {
            if (visited.insert(consumer).second)
            {
                stack.push_back(consumer);
            }
        }
    }
    return false;
}

SpecSheet tinySpecs()
{
    return SpecSheet{
        .cloudSpecs = {NodeSpecTemplate{.id = "cloud", .compute = 2, .memory = 2}},
        .edgeSpecs = {NodeSpecTemplate{.id = "edge", .compute = 1, .memory = 1}},
        .chargerSpecs = {NodeSpecTemplate{.id = "charger", .compute = 1, .memory = 1}},
        .carSpecs = {NodeSpecTemplate{.id = "car", .compute = 1, .memory = 1}},
        .operatorSpecs = {OperatorSpecTemplate{.id = "op", .demand = Demand{.compute = 1, .memory = 1}}}};
}

}

TEST_CASE(TopologyLayoutComputesEdgeCountAndIds)
{
    TopologyConfig config;
    config.cloudNodes = 2;
    config.stations = 5;
    config.carsPerStation = 2;
    config.stationsPerEdge = 2;
    config.sinkCloud = 1;

    const auto layout = makeTopologyLayout(config);
    CHECK_EQ(layout.edgeCount, 3U);
    CHECK_EQ(layout.nodeCount(), 20U);
    CHECK_EQ(layout.cloudId(1), 1U);
    CHECK_EQ(layout.edgeId(1), 3U);
    CHECK_EQ(layout.chargerId(1), 6U);
    CHECK_EQ(layout.chargerId(5), 10U);
    CHECK_EQ(layout.carId(1, 1), 11U);
    CHECK_EQ(layout.carId(5, 2), 20U);
    CHECK_EQ(layout.edgeOfStation(1), 1U);
    CHECK_EQ(layout.edgeOfStation(2), 1U);
    CHECK_EQ(layout.edgeOfStation(3), 2U);
    CHECK_EQ(layout.edgeOfStation(5), 3U);
    CHECK_EQ(layout.directedArcCount(), 54U);
}

TEST_CASE(TopologyGeneratesExpectedNodeAndLinkCounts)
{
    TopologyConfig config;
    config.cloudNodes = 2;
    config.stations = 4;
    config.carsPerStation = 2;
    config.stationsPerEdge = 2;
    const auto specs = defaultSpecSheet();
    const auto instance = generateTopology(config, specs);

    CHECK_EQ(instance.topology.nodes().size(), 16U);
    CHECK_EQ(instance.topology.links().size(), instance.layout.directedArcCount());

    std::size_t stable = 0;
    std::size_t temporary = 0;
    for (const auto& node : instance.topology.nodes())
    {
        if (node.kind == NodeKind::STABLE)
        {
            ++stable;
        }
        else
        {
            ++temporary;
        }
    }
    CHECK_EQ(stable, 8U);
    CHECK_EQ(temporary, 8U);

    CHECK_NEAR(instance.topology.node(instance.layout.cloudId(1)).cost, 1.0, 1e-12);
    CHECK_NEAR(instance.topology.node(instance.layout.carId(1, 1)).cost, 0.1, 1e-12);

    const auto cloudDistance = instance.topology.hopDistance(instance.layout.cloudId(1), instance.layout.cloudId(2));
    CHECK_TRUE(cloudDistance.has_value());
    CHECK_EQ(*cloudDistance, 1U);

    const auto edgeDistance = instance.topology.hopDistance(instance.layout.edgeId(1), instance.layout.edgeId(2));
    CHECK_TRUE(edgeDistance.has_value());
    CHECK_EQ(*edgeDistance, 2U);

    const auto chargerToCar = instance.topology.hopDistance(instance.layout.chargerId(1), instance.layout.carId(1, 1));
    CHECK_TRUE(chargerToCar.has_value());
    CHECK_EQ(*chargerToCar, 1U);

    const auto carToCar = instance.topology.hopDistance(instance.layout.carId(1, 1), instance.layout.carId(1, 2));
    CHECK_TRUE(carToCar.has_value());
    CHECK_EQ(*carToCar, 1U);

    for (const auto& from : instance.topology.nodes())
    {
        for (const auto& to : instance.topology.nodes())
        {
            CHECK_TRUE(instance.topology.hasPath(from.id, to.id));
        }
    }
}

TEST_CASE(TopologyCanConnectEdgesToStationCars)
{
    TopologyConfig directConfig;
    directConfig.cloudNodes = 1;
    directConfig.stations = 2;
    directConfig.carsPerStation = 2;
    directConfig.stationsPerEdge = 1;
    directConfig.edgeConnectsStationCars = true;
    const auto specs = defaultSpecSheet();
    const auto direct = generateTopology(directConfig, specs);

    CHECK_EQ(direct.topology.links().size(), direct.layout.directedArcCount());
    CHECK_EQ(direct.layout.directedArcCount(), 28U);
    const auto directDistance = direct.topology.hopDistance(direct.layout.edgeId(1), direct.layout.carId(1, 1));
    CHECK_TRUE(directDistance.has_value());
    CHECK_EQ(*directDistance, 1U);

    directConfig.edgeConnectsStationCars = false;
    const auto gatewayOnly = generateTopology(directConfig, specs);
    const auto gatewayDistance = gatewayOnly.topology.hopDistance(gatewayOnly.layout.edgeId(1), gatewayOnly.layout.carId(1, 1));
    CHECK_TRUE(gatewayDistance.has_value());
    CHECK_EQ(*gatewayDistance, 2U);
}

TEST_CASE(TopologySamplesNodeSpecsFromLists)
{
    TopologyConfig config;
    config.cloudNodes = 1;
    config.stations = 3;
    config.carsPerStation = 1;
    config.stationsPerEdge = 1;
    const auto specs = defaultSpecSheet();
    const auto instance = generateTopology(config, specs);

    for (const auto& node : instance.topology.nodes())
    {
        if (node.id <= instance.layout.cloudCount)
        {
            CHECK_TRUE(containsNodeSpec(specs.cloudSpecs, node.compute, node.memory));
        }
        else if (node.id <= instance.layout.edgeBase + instance.layout.edgeCount - 1)
        {
            CHECK_TRUE(containsNodeSpec(specs.edgeSpecs, node.compute, node.memory));
        }
        else if (node.id < instance.layout.carBase)
        {
            CHECK_TRUE(containsNodeSpec(specs.chargerSpecs, node.compute, node.memory));
        }
        else
        {
            CHECK_TRUE(containsNodeSpec(specs.carSpecs, node.compute, node.memory));
        }
    }
}

TEST_CASE(TopologyIsDeterministicForASeed)
{
    TopologyConfig config;
    config.cloudNodes = 2;
    config.stations = 4;
    config.carsPerStation = 2;
    config.stationsPerEdge = 2;
    config.seed = 42;
    const auto specs = defaultSpecSheet();
    const auto first = generateTopology(config, specs);
    const auto second = generateTopology(config, specs);

    CHECK_EQ(first.topology.nodes().size(), second.topology.nodes().size());
    CHECK_EQ(first.topology.links().size(), second.topology.links().size());
    for (std::size_t index = 0; index < first.topology.nodes().size(); ++index)
    {
        const auto& lhs = first.topology.nodes()[index];
        const auto& rhs = second.topology.nodes()[index];
        CHECK_EQ(lhs.id, rhs.id);
        CHECK_EQ(lhs.compute, rhs.compute);
        CHECK_EQ(lhs.memory, rhs.memory);
    }
}

TEST_CASE(GraphGeneratesChain)
{
    TopologyConfig topologyConfig;
    topologyConfig.cloudNodes = 2;
    topologyConfig.stations = 4;
    topologyConfig.carsPerStation = 2;
    topologyConfig.stationsPerEdge = 2;
    const auto specs = defaultSpecSheet();
    const auto topology = generateTopology(topologyConfig, specs);

    GraphConfig config;
    config.nodes = 8;
    config.mode = GraphMode::CHAIN;
    config.sources = 1;
    const auto instance = generateGraph(config, topology.topology, topology.layout, specs);

    CHECK_EQ(instance.graph.operators().size(), 8U);
    CHECK_EQ(instance.graph.edges().size(), 7U);
    CHECK_EQ(instance.graph.consumersOf(1).size(), 1U);
    CHECK_EQ(instance.graph.producersOf(8).size(), 1U);
    const auto sourcePin = instance.graph.pinnedHostOf(1);
    const auto sinkPin = instance.graph.pinnedHostOf(8);
    CHECK_TRUE(sourcePin.has_value());
    CHECK_TRUE(sinkPin.has_value());
    CHECK_EQ(sourcePin.value(), topology.layout.chargerId(1));
    CHECK_EQ(sinkPin.value(), topology.layout.cloudId(1));
    CHECK_TRUE(stableFirstFitFeasible(topology.topology, instance.graph));

    for (const auto id : instance.graph.operators())
    {
        CHECK_TRUE(containsDemand(specs.operatorSpecs, instance.graph.demandOf(id)));
    }
}

TEST_CASE(GraphCanBeRepinnedForAnotherTopology)
{
    const auto specs = defaultSpecSheet();
    TopologyConfig smallConfig;
    smallConfig.cloudNodes = 2;
    smallConfig.stations = 2;
    smallConfig.carsPerStation = 1;
    smallConfig.stationsPerEdge = 2;
    const auto smallTopology = generateTopology(smallConfig, specs);

    GraphConfig graphConfig;
    graphConfig.nodes = 8;
    graphConfig.mode = GraphMode::CHAIN;
    graphConfig.sources = 1;
    const auto instance = generateGraph(graphConfig, smallTopology.topology, smallTopology.layout, specs);

    TopologyConfig largeConfig = smallConfig;
    largeConfig.stations = 8;
    const auto largeTopology = generateTopology(largeConfig, specs);

    const auto repinned = repinGraph(instance.graph, largeTopology.layout, 1, 1);
    CHECK_EQ(repinned.operators().size(), instance.graph.operators().size());
    CHECK_EQ(repinned.edges().size(), instance.graph.edges().size());
    for (const auto id : instance.graph.operators())
    {
        CHECK_TRUE(repinned.demandOf(id) == instance.graph.demandOf(id));
    }
    const auto sourcePin = repinned.pinnedHostOf(1);
    const auto sinkPin = repinned.pinnedHostOf(8);
    CHECK_TRUE(sourcePin.has_value());
    CHECK_TRUE(sinkPin.has_value());
    CHECK_EQ(sourcePin.value(), largeTopology.layout.chargerId(1));
    CHECK_EQ(sinkPin.value(), largeTopology.layout.cloudId(1));
}

TEST_CASE(GraphGeneratesStar)
{
    TopologyConfig topologyConfig;
    topologyConfig.cloudNodes = 2;
    topologyConfig.stations = 4;
    topologyConfig.carsPerStation = 2;
    topologyConfig.stationsPerEdge = 2;
    const auto specs = defaultSpecSheet();
    const auto topology = generateTopology(topologyConfig, specs);

    GraphConfig config;
    config.nodes = 7;
    config.mode = GraphMode::STAR;
    config.sources = 1;
    const auto instance = generateGraph(config, topology.topology, topology.layout, specs);

    CHECK_EQ(instance.graph.operators().size(), 7U);
    CHECK_EQ(instance.graph.consumersOf(2).size(), 5U); /// four leaves + sink
    CHECK_EQ(instance.graph.producersOf(7).size(), 5U); /// centre + four leaves
    CHECK_EQ(instance.graph.producersOf(3).size(), 1U); /// centre
    CHECK_EQ(instance.graph.consumersOf(3).size(), 1U); /// sink
}

TEST_CASE(GraphGeneratesBus)
{
    TopologyConfig topologyConfig;
    topologyConfig.cloudNodes = 2;
    topologyConfig.stations = 4;
    topologyConfig.carsPerStation = 2;
    topologyConfig.stationsPerEdge = 2;
    const auto specs = defaultSpecSheet();
    const auto topology = generateTopology(topologyConfig, specs);

    GraphConfig config;
    config.nodes = 6;
    config.mode = GraphMode::BUS;
    config.sources = 2;
    const auto instance = generateGraph(config, topology.topology, topology.layout, specs);

    CHECK_EQ(instance.graph.operators().size(), 6U);
    CHECK_EQ(instance.graph.edges().size(), 5U);
    CHECK_TRUE(hasNeighbour(instance.graph.producersOf(3), 1));
    CHECK_TRUE(hasNeighbour(instance.graph.producersOf(4), 2));
    CHECK_TRUE(hasNeighbour(instance.graph.producersOf(4), 3));
    CHECK_TRUE(hasNeighbour(instance.graph.producersOf(5), 4));
    CHECK_TRUE(hasNeighbour(instance.graph.producersOf(6), 5));
}

TEST_CASE(GraphGeneratesLayered)
{
    TopologyConfig topologyConfig;
    topologyConfig.cloudNodes = 2;
    topologyConfig.stations = 4;
    topologyConfig.carsPerStation = 2;
    topologyConfig.stationsPerEdge = 2;
    const auto specs = defaultSpecSheet();
    const auto topology = generateTopology(topologyConfig, specs);

    GraphConfig config;
    config.nodes = 12;
    config.mode = GraphMode::LAYERED;
    config.sources = 2;
    const auto instance = generateGraph(config, topology.topology, topology.layout, specs);

    CHECK_EQ(instance.graph.operators().size(), 12U);
    const auto reachable = reachableFrom(instance.graph, {1, 2});
    CHECK_EQ(reachable.size(), 12U);
    for (const auto id : instance.graph.operators())
    {
        if (id > 2)
        {
            CHECK_TRUE(!instance.graph.producersOf(id).empty());
        }
        if (id < 12)
        {
            CHECK_TRUE(!instance.graph.consumersOf(id).empty());
        }
        CHECK_TRUE(reachesSink(instance.graph, id, 12));
    }
    const auto firstSourcePin = instance.graph.pinnedHostOf(1);
    const auto secondSourcePin = instance.graph.pinnedHostOf(2);
    const auto sinkPin = instance.graph.pinnedHostOf(12);
    CHECK_TRUE(firstSourcePin.has_value());
    CHECK_TRUE(secondSourcePin.has_value());
    CHECK_TRUE(sinkPin.has_value());
    CHECK_EQ(firstSourcePin.value(), topology.layout.chargerId(1));
    CHECK_EQ(secondSourcePin.value(), topology.layout.chargerId(2));
    CHECK_EQ(sinkPin.value(), topology.layout.cloudId(1));
}

TEST_CASE(GraphLayeredConnectsEverySource)
{
    TopologyConfig topologyConfig;
    topologyConfig.cloudNodes = 2;
    topologyConfig.stations = 5;
    topologyConfig.carsPerStation = 2;
    topologyConfig.stationsPerEdge = 2;
    const auto specs = defaultSpecSheet();
    const auto topology = generateTopology(topologyConfig, specs);

    GraphConfig config;
    config.nodes = 10;
    config.mode = GraphMode::LAYERED;
    config.sources = 4;
    const auto instance = generateGraph(config, topology.topology, topology.layout, specs);

    for (OperatorId source = 1; source <= 4; ++source)
    {
        CHECK_TRUE(!instance.graph.consumersOf(source).empty());
    }
    const auto reachable = reachableFrom(instance.graph, {1, 2, 3, 4});
    CHECK_EQ(reachable.size(), 10U);
}

TEST_CASE(GraphThrowsWhenNoFeasibleDemandFits)
{
    const auto specs = tinySpecs();
    TopologyConfig topologyConfig;
    topologyConfig.cloudNodes = 1;
    topologyConfig.stations = 2;
    topologyConfig.carsPerStation = 1;
    topologyConfig.stationsPerEdge = 1;
    const auto topology = generateTopology(topologyConfig, specs);

    GraphConfig config;
    config.nodes = 100;
    config.mode = GraphMode::CHAIN;
    config.sources = 1;
    config.requireFeasible = true;
    config.maxAttempts = 2;

    CHECK_THROWS_AS(generateGraph(config, topology.topology, topology.layout, specs), std::runtime_error);

    config.requireFeasible = false;
    const auto instance = generateGraph(config, topology.topology, topology.layout, specs);
    CHECK_EQ(instance.graph.operators().size(), 100U);
}

TEST_CASE(GraphRejectsImpossibleConfigurations)
{
    const auto specs = defaultSpecSheet();
    TopologyConfig topologyConfig;
    topologyConfig.cloudNodes = 2;
    topologyConfig.stations = 2;
    topologyConfig.carsPerStation = 1;
    topologyConfig.stationsPerEdge = 1;
    const auto topology = generateTopology(topologyConfig, specs);

    GraphConfig tooFew;
    tooFew.nodes = 2;
    tooFew.sources = 1;
    CHECK_THROWS_AS(generateGraph(tooFew, topology.topology, topology.layout, specs), std::invalid_argument);

    GraphConfig tooManySources;
    tooManySources.nodes = 10;
    tooManySources.sources = 5;
    CHECK_THROWS_AS(generateGraph(tooManySources, topology.topology, topology.layout, specs), std::invalid_argument);

    GraphConfig badSink;
    badSink.nodes = 10;
    badSink.sinkCloud = 3;
    CHECK_THROWS_AS(generateGraph(badSink, topology.topology, topology.layout, specs), std::invalid_argument);

    GraphConfig validGraph;
    validGraph.nodes = 10;
    TopologyConfig largerTopologyConfig;
    largerTopologyConfig.cloudNodes = 3;
    largerTopologyConfig.stations = 3;
    largerTopologyConfig.carsPerStation = 1;
    largerTopologyConfig.stationsPerEdge = 1;
    const auto largerTopology = generateTopology(largerTopologyConfig, specs);
    CHECK_THROWS_AS(
        generateGraph(validGraph, topology.topology, largerTopology.layout, specs), std::invalid_argument);

    Topology unfinalized;
    unfinalized.addNode(test_helpers::stableNode(1));
    CHECK_THROWS_AS(generateGraph(validGraph, unfinalized, topology.layout, specs), std::invalid_argument);
}

TEST_CASE(TextRenderUsesTheDocumentedFormat)
{
    TopologyConfig topologyConfig;
    topologyConfig.cloudNodes = 1;
    topologyConfig.stations = 2;
    topologyConfig.carsPerStation = 1;
    topologyConfig.stationsPerEdge = 1;
    const auto specs = defaultSpecSheet();
    const auto topology = generateTopology(topologyConfig, specs);

    const auto topologyText = renderTopology(topology.topology);
    CHECK_TRUE(topologyText.find("cloud_1[内存：32G，CPU核心数量：16，运营成本：1元/秒]") != std::string::npos);
    CHECK_TRUE(topologyText.find("edge_1 -> charger_1") != std::string::npos);

    GraphConfig config;
    config.nodes = 4;
    config.mode = GraphMode::CHAIN;
    config.sources = 1;
    const auto instance = generateGraph(config, topology.topology, topology.layout, specs);
    const auto graphText = renderGraph(instance.graph);
    CHECK_TRUE(graphText.find("node_1{需求内存：") != std::string::npos);
    CHECK_TRUE(graphText.find("node_1 -> node_2") != std::string::npos);

    const auto result = placeMGPA(test_helpers::makeInput(instance.graph, topology.topology));
    const auto placementText = renderPlacement(instance.graph, topology.topology, result.placement);
    CHECK_TRUE(placementText.find("node_1 -> charger_1") != std::string::npos);
    CHECK_TRUE(placementText.find("node_4 -> cloud_1") != std::string::npos);
}
