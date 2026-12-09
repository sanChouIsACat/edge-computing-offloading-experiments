#include "io/ConfigLoader.hpp"

#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <string>

#include "core/Specs.hpp"
#include "generators/GraphGenerator.hpp"
#include "generators/TopologyGenerator.hpp"

namespace offline
{
namespace
{

const YamlNode& requireMap(const YamlNode& node, const std::string& what)
{
    if (!node.isMap())
    {
        throw std::invalid_argument(what + " must be a YAML map");
    }
    return node;
}

std::uint32_t readU32(const YamlNode& node, const std::string& key)
{
    return node.at(key).as<std::uint32_t>();
}

std::uint64_t readU64(const YamlNode& node, const std::string& key)
{
    return node.at(key).as<std::uint64_t>();
}

double readDouble(const YamlNode& node, const std::string& key)
{
    return node.at(key).as<double>();
}

NodeSpecTemplate readNodeSpec(const YamlNode& node, const std::string& fallbackId)
{
    requireMap(node, "node specification");
    NodeSpecTemplate result;
    result.id = node.contains("id") ? node.at("id").as<std::string>() : fallbackId;
    if (node.contains("cpu"))
    {
        result.compute = node.at("cpu").as<std::uint32_t>();
    }
    else if (node.contains("compute"))
    {
        result.compute = node.at("compute").as<std::uint32_t>();
    }
    else
    {
        throw std::invalid_argument("node specification " + result.id + " has no cpu/compute");
    }

    if (node.contains("memory_gb"))
    {
        result.memory = node.at("memory_gb").as<std::uint32_t>();
    }
    else if (node.contains("memory"))
    {
        result.memory = node.at("memory").as<std::uint32_t>();
    }
    else
    {
        throw std::invalid_argument("node specification " + result.id + " has no memory_gb/memory");
    }
    return result;
}

std::vector<NodeSpecTemplate> readNodeSpecList(
    const YamlNode& root, const std::string& key, const std::string& role)
{
    const auto& node = root.at(key);
    std::vector<NodeSpecTemplate> result;
    if (node.isSequence())
    {
        for (std::size_t index = 0; index < node.size(); ++index)
        {
            result.push_back(readNodeSpec(node.at(index), role + "_" + std::to_string(index + 1)));
        }
    }
    else
    {
        result.push_back(readNodeSpec(node, role));
    }
    return result;
}

GraphMode readGraphMode(const std::string& raw)
{
    std::string mode = raw;
    for (auto& character : mode)
    {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    if (mode == "chain")
    {
        return GraphMode::CHAIN;
    }
    if (mode == "star")
    {
        return GraphMode::STAR;
    }
    if (mode == "bus")
    {
        return GraphMode::BUS;
    }
    if (mode == "layered")
    {
        return GraphMode::LAYERED;
    }
    throw std::invalid_argument("unknown graph mode '" + raw + "' (expected chain/star/bus/layered)");
}

}

TopologyConfig loadTopologyConfig(const YamlNode& root)
{
    requireMap(root, "topology.yaml");
    TopologyConfig config;
    config.cloudNodes = readU32(root, "cloud_nodes");
    config.stations = readU32(root, "stations");
    config.carsPerStation = readU32(root, "cars_per_station");
    config.stationsPerEdge = readU32(root, "stations_per_edge");
    config.sinkCloud = readU32(root, "sink_cloud");
    if (root.contains("seed"))
    {
        config.seed = readU64(root, "seed");
    }
    if (root.contains("edge_connects_station_cars"))
    {
        config.edgeConnectsStationCars = root.at("edge_connects_station_cars").as<bool>();
    }
    return config;
}

SpecSheet loadSpecSheet(const YamlNode& root)
{
    requireMap(root, "specs.yaml");
    SpecSheet specs;
    specs.cloudSpecs = readNodeSpecList(root, "cloud_spec", "cloud");
    specs.edgeSpecs = readNodeSpecList(root, "edge_spec", "edge");
    specs.chargerSpecs = readNodeSpecList(root, "charger_specs", "charger");
    specs.carSpecs = readNodeSpecList(root, "car_specs", "car");

    if (root.contains("alpha"))
    {
        const auto& alpha = requireMap(root.at("alpha"), "alpha");
        if (alpha.contains("cloud"))
        {
            specs.cloudAlpha = readDouble(alpha, "cloud");
        }
        if (alpha.contains("edge"))
        {
            specs.edgeAlpha = readDouble(alpha, "edge");
        }
        if (alpha.contains("charger"))
        {
            specs.chargerAlpha = readDouble(alpha, "charger");
        }
        if (alpha.contains("car"))
        {
            specs.carAlpha = readDouble(alpha, "car");
        }
    }

    const auto& operators = root.at("operator_specs");
    if (!operators.isSequence())
    {
        throw std::invalid_argument("operator_specs must be a YAML sequence");
    }
    for (std::size_t index = 0; index < operators.size(); ++index)
    {
        const auto& entry = requireMap(operators.at(index), "operator_specs entry");
        OperatorSpecTemplate spec;
        spec.id = entry.contains("id") ? entry.at("id").as<std::string>() : "op_" + std::to_string(index + 1);
        if (entry.contains("compute"))
        {
            spec.demand.compute = entry.at("compute").as<std::uint32_t>();
        }
        else if (entry.contains("cpu"))
        {
            spec.demand.compute = entry.at("cpu").as<std::uint32_t>();
        }
        else
        {
            throw std::invalid_argument("operator spec " + spec.id + " has no compute");
        }
        if (entry.contains("memory_gb"))
        {
            spec.demand.memory = entry.at("memory_gb").as<std::uint32_t>();
        }
        else if (entry.contains("memory"))
        {
            spec.demand.memory = entry.at("memory").as<std::uint32_t>();
        }
        else
        {
            throw std::invalid_argument("operator spec " + spec.id + " has no memory_gb");
        }
        specs.operatorSpecs.push_back(std::move(spec));
    }

    validateSpecSheet(specs);
    return specs;
}

GraphConfig loadGraphConfig(const YamlNode& root)
{
    requireMap(root, "graph template");
    GraphConfig config;
    config.nodes = readU32(root, "nodes");
    config.mode = readGraphMode(root.at("mode").as<std::string>());
    if (root.contains("sources"))
    {
        config.sources = readU32(root, "sources");
    }
    if (root.contains("sink_cloud"))
    {
        config.sinkCloud = readU32(root, "sink_cloud");
    }
    if (root.contains("seed"))
    {
        config.seed = readU64(root, "seed");
    }
    if (root.contains("max_fanout"))
    {
        config.maxFanout = readU32(root, "max_fanout");
    }
    if (root.contains("require_feasible"))
    {
        config.requireFeasible = root.at("require_feasible").as<bool>();
    }
    if (root.contains("repeats"))
    {
        config.repeats = readU32(root, "repeats");
    }
    return config;
}

PlacementConfig loadPlacementConfig(const YamlNode& specs)
{
    const auto& node = requireMap(specs.at("placement"), "placement");
    PlacementConfig config;
    config.beta = readDouble(node, "beta");
    config.hopDecay = readDouble(node, "hop_decay");
    config.alphaBar = readDouble(node, "alpha_bar");
    config.bidStep = readDouble(node, "bid_step");
    if (config.beta < 0.0 || config.beta > 1.0)
    {
        throw std::invalid_argument("placement.beta must be in [0, 1]");
    }
    if (config.hopDecay <= 0.0 || config.hopDecay > 1.0)
    {
        throw std::invalid_argument("placement.hop_decay must be in (0, 1]");
    }
    if (config.alphaBar < 0.0)
    {
        throw std::invalid_argument("placement.alpha_bar must be non-negative");
    }
    if (config.bidStep <= 0.0)
    {
        throw std::invalid_argument("placement.bid_step must be positive");
    }
    return config;
}

LoadedTemplates loadTemplates(
    const std::filesystem::path& topologyPath,
    const std::filesystem::path& specsPath,
    const std::filesystem::path& graphPath)
{
    const auto topologyRoot = YamlNode::parseFile(topologyPath);
    const auto specsRoot = YamlNode::parseFile(specsPath);
    const auto graphRoot = YamlNode::parseFile(graphPath);

    LoadedTemplates templates{
        .topology = loadTopologyConfig(topologyRoot),
        .specs = loadSpecSheet(specsRoot),
        .graph = loadGraphConfig(graphRoot),
        .placement = loadPlacementConfig(specsRoot)};
    if (templates.topology.sinkCloud != templates.graph.sinkCloud)
    {
        throw std::invalid_argument(
            "topology.sink_cloud and graph.sink_cloud must match (" + std::to_string(templates.topology.sinkCloud)
            + " vs " + std::to_string(templates.graph.sinkCloud) + ")");
    }
    if (templates.graph.sources > templates.topology.stations)
    {
        throw std::invalid_argument("graph.sources must not exceed topology.stations");
    }
    if (templates.graph.repeats == 0)
    {
        throw std::invalid_argument("graph.repeats must be positive");
    }
    return templates;
}

}
