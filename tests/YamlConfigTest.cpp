#include "TestFramework.hpp"

#include <filesystem>
#include <fstream>
#include <string>

#include "io/ConfigLoader.hpp"
#include "io/Yaml.hpp"

using namespace offline;

TEST_CASE(YamlParsesTheProjectTemplates)
{
    const auto templateDir = std::filesystem::path(OFFLINE_SOURCE_DIR) / "template";
    const auto templates = loadTemplates(
        templateDir / "topology.yaml", templateDir / "specs.yaml", templateDir / "baseline_graph.yaml");

    CHECK_EQ(templates.topology.cloudNodes, 2U);
    CHECK_EQ(templates.topology.stations, 4U);
    CHECK_EQ(templates.topology.carsPerStation, 2U);
    CHECK_EQ(templates.topology.stationsPerEdge, 2U);
    CHECK_EQ(templates.topology.sinkCloud, 1U);
    CHECK_EQ(templates.topology.edgeConnectsStationCars, false);

    CHECK_EQ(templates.specs.cloudSpecs.size(), 1U);
    CHECK_EQ(templates.specs.chargerSpecs.size(), 2U);
    CHECK_EQ(templates.specs.chargerSpecs[0].compute, 4U);
    CHECK_EQ(templates.specs.chargerSpecs[1].memory, 4U);
    CHECK_EQ(templates.specs.carSpecs.size(), 2U);
    CHECK_EQ(templates.specs.operatorSpecs.size(), 4U);
    CHECK_NEAR(templates.specs.carAlpha, 0.1, 1e-12);

    CHECK_EQ(templates.graph.nodes, 12U);
    CHECK_EQ(templates.graph.mode, GraphMode::LAYERED);
    CHECK_EQ(templates.graph.sources, 1U);
    CHECK_EQ(templates.graph.repeats, 1U);

    CHECK_NEAR(templates.placement.beta, 0.5, 1e-12);
    CHECK_NEAR(templates.placement.hopDecay, 0.5, 1e-12);
    CHECK_NEAR(templates.placement.alphaBar, 1.0, 1e-12);
    CHECK_NEAR(templates.placement.bidStep, 0.1, 1e-12);
}

TEST_CASE(YamlParsesInlineMapsCommentsAndLists)
{
    const auto root = YamlNode::parse(R"(
# a comment
a: 1
b:
  c: 2.5
  d: "hello, world"
list:
  - {id: x, cpu: 4, memory_gb: 8}
  - {id: y, cpu: 2, memory_gb: 4}
scalars: [1, 2, 3]
)");

    CHECK_EQ(root.at("a").as<int>(), 1);
    CHECK_NEAR(root.at("b").at("c").as<double>(), 2.5, 1e-12);
    CHECK_EQ(root.at("b").at("d").as<std::string>(), "hello, world");
    CHECK_EQ(root.at("list").size(), 2U);
    CHECK_EQ(root.at("list").at(0).at("cpu").as<int>(), 4);
    CHECK_EQ(root.at("list").at(1).at("id").as<std::string>(), "y");
    CHECK_EQ(root.at("scalars").size(), 3U);
    CHECK_EQ(root.at("scalars").at(2).as<int>(), 3);
}

TEST_CASE(YamlRejectsMalformedInput)
{
    CHECK_THROWS_AS(YamlNode::parse("a: 1\na: 2\n"), std::exception);
    CHECK_THROWS_AS(YamlNode::parse("a:\n\tb: 1\n"), std::exception);
    CHECK_THROWS_AS(YamlNode::parse("a: [1, 2\n"), std::exception);
    CHECK_THROWS_AS(YamlNode::parse("a: 1\n  b: 2\n"), std::exception);
}

TEST_CASE(ConfigLoaderRejectsMismatchedSinkClouds)
{
    const auto templateDir = std::filesystem::path(OFFLINE_SOURCE_DIR) / "template";
    const auto topology = YamlNode::parse("cloud_nodes: 2\nstations: 4\ncars_per_station: 1\n"
                                          "stations_per_edge: 2\nsink_cloud: 2\n");
    const auto specs = YamlNode::parseFile(templateDir / "specs.yaml");
    const auto graph = YamlNode::parse("nodes: 6\nmode: chain\nsink_cloud: 1\n");

    const auto loadedTopology = loadTopologyConfig(topology);
    const auto loadedSpecs = loadSpecSheet(specs);
    const auto loadedGraph = loadGraphConfig(graph);
    CHECK_EQ(loadedTopology.sinkCloud, 2U);
    CHECK_EQ(loadedGraph.sinkCloud, 1U);
    CHECK_EQ(loadedSpecs.chargerSpecs.size(), 2U);

    /// The loader used by the CLI reads the three files from disk; build temporary files with the mismatch.
    const auto temp = std::filesystem::temp_directory_path() / "nes-exps-offline-config-test";
    std::filesystem::remove_all(temp);
    std::filesystem::create_directories(temp);
    {
        std::ofstream topologyFile(temp / "topology.yaml");
        topologyFile << "cloud_nodes: 2\nstations: 4\ncars_per_station: 1\nstations_per_edge: 2\nsink_cloud: 2\n";
        std::ofstream specsFile(temp / "specs.yaml");
        specsFile << "cloud_spec: {cpu: 16, memory_gb: 32}\n"
                  << "edge_spec: {cpu: 8, memory_gb: 16}\n"
                  << "charger_specs: [{cpu: 4, memory_gb: 8}]\n"
                  << "car_specs: [{cpu: 2, memory_gb: 4}]\n"
                  << "operator_specs: [{compute: 1, memory_gb: 1}]\n"
                  << "placement: {beta: 0.5, hop_decay: 0.5, alpha_bar: 1.0, bid_step: 0.1}\n";
        std::ofstream graphFile(temp / "graph.yaml");
        graphFile << "nodes: 6\nmode: chain\nsink_cloud: 1\n";
    }
    CHECK_THROWS_AS(
        loadTemplates(temp / "topology.yaml", temp / "specs.yaml", temp / "graph.yaml"), std::invalid_argument);
    std::filesystem::remove_all(temp);
}
