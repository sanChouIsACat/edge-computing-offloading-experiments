#include "generators/TopologyGenerator.hpp"

#include <cstddef>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace offline
{
namespace
{

template <typename T>
const T& pick(const std::vector<T>& templates, std::mt19937_64& rng)
{
    return templates[static_cast<std::size_t>(rng() % templates.size())];
}

NodeSpec makeNode(
    NodeId id,
    std::string name,
    NodeKind kind,
    const NodeSpecTemplate& specTemplate,
    Cost cost)
{
    return NodeSpec{
        .id = id,
        .name = std::move(name),
        .kind = kind,
        .compute = specTemplate.compute,
        .memory = specTemplate.memory,
        .cost = cost};
}

}

NodeId TopologyLayout::cloudId(std::uint32_t index) const
{
    if (index == 0 || index > cloudCount)
    {
        throw std::out_of_range("cloud index out of range");
    }
    return static_cast<NodeId>(cloudBase + index - 1);
}

NodeId TopologyLayout::edgeId(std::uint32_t index) const
{
    if (index == 0 || index > edgeCount)
    {
        throw std::out_of_range("edge index out of range");
    }
    return static_cast<NodeId>(edgeBase + index - 1);
}

NodeId TopologyLayout::chargerId(std::uint32_t index) const
{
    if (index == 0 || index > chargerCount)
    {
        throw std::out_of_range("charger index out of range");
    }
    return static_cast<NodeId>(chargerBase + index - 1);
}

NodeId TopologyLayout::carId(std::uint32_t station, std::uint32_t car) const
{
    if (station == 0 || station > chargerCount || car == 0 || car > carsPerStation)
    {
        throw std::out_of_range("car index out of range");
    }
    return static_cast<NodeId>(carBase + (station - 1) * carsPerStation + (car - 1));
}

std::uint32_t TopologyLayout::edgeOfStation(std::uint32_t station) const
{
    if (station == 0 || station > chargerCount)
    {
        throw std::out_of_range("station index out of range");
    }
    return (station - 1) / stationsPerEdge + 1;
}

std::uint32_t TopologyLayout::nodeCount() const
{
    return cloudCount + edgeCount + chargerCount + chargerCount * carsPerStation;
}

std::uint32_t TopologyLayout::directedArcCount() const
{
    std::uint64_t arcs = 0;
    arcs += static_cast<std::uint64_t>(cloudCount) * (cloudCount - 1);
    arcs += 2ULL * cloudCount * edgeCount;
    arcs += 2ULL * chargerCount;
    arcs += static_cast<std::uint64_t>(chargerCount) * carsPerStation * (carsPerStation + 1);
    if (edgeConnectsStationCars)
    {
        arcs += 2ULL * chargerCount * carsPerStation;
    }
    return static_cast<std::uint32_t>(arcs);
}

TopologyLayout makeTopologyLayout(const TopologyConfig& config)
{
    if (config.cloudNodes == 0)
    {
        throw std::invalid_argument("topology: cloudNodes (A) must be positive");
    }
    if (config.stations == 0)
    {
        throw std::invalid_argument("topology: stations (C) must be positive");
    }
    if (config.stationsPerEdge == 0)
    {
        throw std::invalid_argument("topology: stationsPerEdge (E) must be positive");
    }
    if (config.sinkCloud == 0 || config.sinkCloud > config.cloudNodes)
    {
        throw std::invalid_argument("topology: sinkCloud must be within 1..cloudNodes");
    }

    TopologyLayout layout;
    layout.cloudCount = config.cloudNodes;
    layout.chargerCount = config.stations;
    layout.carsPerStation = config.carsPerStation;
    layout.stationsPerEdge = config.stationsPerEdge;
    layout.edgeCount = (config.stations + config.stationsPerEdge - 1) / config.stationsPerEdge;
    layout.sinkCloud = config.sinkCloud;
    layout.edgeConnectsStationCars = config.edgeConnectsStationCars;

    layout.cloudBase = 1;
    layout.edgeBase = static_cast<NodeId>(layout.cloudBase + layout.cloudCount);
    layout.chargerBase = static_cast<NodeId>(layout.edgeBase + layout.edgeCount);
    layout.carBase = static_cast<NodeId>(layout.chargerBase + layout.chargerCount);
    return layout;
}

TopologyInstance generateTopology(const TopologyConfig& config, const SpecSheet& specs)
{
    validateSpecSheet(specs);
    const auto layout = makeTopologyLayout(config);
    std::mt19937_64 rng(config.seed);

    Topology topology;
    for (std::uint32_t index = 1; index <= layout.cloudCount; ++index)
    {
        topology.addNode(makeNode(
            layout.cloudId(index),
            "cloud_" + std::to_string(index),
            NodeKind::STABLE,
            pick(specs.cloudSpecs, rng),
            specs.cloudAlpha));
    }
    for (std::uint32_t index = 1; index <= layout.edgeCount; ++index)
    {
        topology.addNode(makeNode(
            layout.edgeId(index),
            "edge_" + std::to_string(index),
            NodeKind::STABLE,
            pick(specs.edgeSpecs, rng),
            specs.edgeAlpha));
    }
    for (std::uint32_t station = 1; station <= layout.chargerCount; ++station)
    {
        topology.addNode(makeNode(
            layout.chargerId(station),
            "charger_" + std::to_string(station),
            NodeKind::STABLE,
            pick(specs.chargerSpecs, rng),
            specs.chargerAlpha));
        for (std::uint32_t car = 1; car <= layout.carsPerStation; ++car)
        {
            topology.addNode(makeNode(
                layout.carId(station, car),
                "car_" + std::to_string(station) + "_" + std::to_string(car),
                NodeKind::TEMPORARY,
                pick(specs.carSpecs, rng),
                specs.carAlpha));
        }
    }

    const auto addUndirected = [&](NodeId lhs, NodeId rhs)
    {
        topology.addLink(lhs, rhs);
        topology.addLink(rhs, lhs);
    };

    /// Data-centre full mesh.
    for (std::uint32_t lhs = 1; lhs <= layout.cloudCount; ++lhs)
    {
        for (std::uint32_t rhs = lhs + 1; rhs <= layout.cloudCount; ++rhs)
        {
            addUndirected(layout.cloudId(lhs), layout.cloudId(rhs));
        }
    }

    /// Complete bipartite cloud-edge.
    for (std::uint32_t cloud = 1; cloud <= layout.cloudCount; ++cloud)
    {
        for (std::uint32_t edge = 1; edge <= layout.edgeCount; ++edge)
        {
            addUndirected(layout.cloudId(cloud), layout.edgeId(edge));
        }
    }

    for (std::uint32_t station = 1; station <= layout.chargerCount; ++station)
    {
        const auto edge = layout.edgeOfStation(station);
        addUndirected(layout.edgeId(edge), layout.chargerId(station));

        /// Station-internal full mesh: charger <-> every car, and car <-> car.
        for (std::uint32_t car = 1; car <= layout.carsPerStation; ++car)
        {
            addUndirected(layout.chargerId(station), layout.carId(station, car));
            if (config.edgeConnectsStationCars)
            {
                addUndirected(layout.edgeId(edge), layout.carId(station, car));
            }
        }
        for (std::uint32_t lhs = 1; lhs <= layout.carsPerStation; ++lhs)
        {
            for (std::uint32_t rhs = lhs + 1; rhs <= layout.carsPerStation; ++rhs)
            {
                addUndirected(layout.carId(station, lhs), layout.carId(station, rhs));
            }
        }
    }

    topology.finalize();
    return TopologyInstance{.topology = std::move(topology), .layout = layout};
}

}
