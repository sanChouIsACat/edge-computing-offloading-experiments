#pragma once

#include <cstdint>
#include <stdexcept>

#include "core/Specs.hpp"
#include "core/Topology.hpp"
#include "core/Types.hpp"

namespace offline
{

/// The topology parameters from `topology.yaml`.
struct TopologyConfig
{
    /// A: data-centre compute nodes, fully connected.
    std::uint32_t cloudNodes{2};
    /// C: charging stations.
    std::uint32_t stations{8};
    /// D: temporary nodes per station.
    std::uint32_t carsPerStation{2};
    /// E: stations per edge server; B = ceil(C / E).
    std::uint32_t stationsPerEdge{2};
    /// 1-based cloud node that hosts the sink.
    std::uint32_t sinkCloud{1};
    std::uint64_t seed{1};
    /// If true, an edge server links to every node of its stations (not only the charger gateway). Default:
    /// false, i.e. edge <-> charger, and cars reach the edge through their charger.
    bool edgeConnectsStationCars{false};
};

/// Derived node-id layout. Ids are 1-based and dense: cloud, edge, charger, car.
struct TopologyLayout
{
    std::uint32_t cloudCount{0};
    std::uint32_t edgeCount{0};
    std::uint32_t chargerCount{0};
    std::uint32_t carsPerStation{0};
    std::uint32_t stationsPerEdge{0};
    NodeId cloudBase{1};
    NodeId edgeBase{1};
    NodeId chargerBase{1};
    NodeId carBase{1};
    std::uint32_t sinkCloud{1};
    bool edgeConnectsStationCars{false};

    [[nodiscard]] NodeId cloudId(std::uint32_t index) const;
    [[nodiscard]] NodeId edgeId(std::uint32_t index) const;
    [[nodiscard]] NodeId chargerId(std::uint32_t index) const;
    /// `station` and `car` are 1-based.
    [[nodiscard]] NodeId carId(std::uint32_t station, std::uint32_t car) const;
    /// 1-based edge that owns a 1-based station.
    [[nodiscard]] std::uint32_t edgeOfStation(std::uint32_t station) const;
    [[nodiscard]] std::uint32_t nodeCount() const;
    [[nodiscard]] std::uint32_t directedArcCount() const;
};

struct TopologyInstance
{
    Topology topology;
    TopologyLayout layout;
};

/// Computes B and the id bases; validates the counts.
[[nodiscard]] TopologyLayout makeTopologyLayout(const TopologyConfig& config);

/// Builds the undirected full-connectivity topology described by `离线实验详细安排.md`:
///   - cloud full mesh;
///   - cloud-edge complete bipartite;
///   - edge_j <-> charger_k for the E stations owned by edge j, j = ceil(k / E);
///   - station-internal full mesh (charger + D cars);
///   - no edge-edge links.
/// Every undirected link is stored as two directed arcs. Node specs are sampled from `specs`.
[[nodiscard]] TopologyInstance generateTopology(const TopologyConfig& config, const SpecSheet& specs);

}
