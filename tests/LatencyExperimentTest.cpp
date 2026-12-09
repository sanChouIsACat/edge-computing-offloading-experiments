#include "TestFramework.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "experiments/LatencyExperiment.hpp"
#include "io/ConfigLoader.hpp"

using namespace offline;

namespace
{

std::string readFile(const std::filesystem::path& path)
{
    std::ifstream file(path);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

}

TEST_CASE(LatencyExperimentWritesHeatmapAndCsv)
{
    const auto templateDir = std::filesystem::path(OFFLINE_SOURCE_DIR) / "template";
    auto templates = loadTemplates(
        templateDir / "topology.yaml", templateDir / "specs.yaml", templateDir / "latency_graph.yaml");
    templates.graph.nodes = 6;
    templates.graph.repeats = 1;

    const auto temp = std::filesystem::temp_directory_path() / "nes-exps-offline-latency-test";
    std::filesystem::remove_all(temp);

    LatencyExperimentConfig config{
        .topology = templates.topology,
        .specs = templates.specs,
        .graph = templates.graph,
        .placement = templates.placement,
        .stationsStart = 2,
        .stationsEnd = 4,
        .nodeStart = 4,
        .nodeEnd = 8,
        .samples = 3,
        .debug = true,
        .runName = "test"};
    const auto result = runLatencyExperiment(config, temp / "test");

    CHECK_EQ(result.cells.size(), 9U);
    for (const auto& cell : result.cells)
    {
        CHECK_TRUE(cell.ok);
    }
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "MGPA.svg"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "times.csv"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2_nodes_4" / "topology.txt"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2_nodes_4" / "graph.txt"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2_nodes_4" / "mgpa" / "placement.txt"));

    const auto svg = readFile(result.experimentDir / "MGPA.svg");
    CHECK_TRUE(svg.find("<svg") != std::string::npos);
    CHECK_TRUE(svg.find("MGPA placement time") != std::string::npos);

    const auto csv = readFile(result.experimentDir / "times.csv");
    CHECK_TRUE(csv.find("algorithm,stations,nodes,time_ms,score,status") != std::string::npos);
    CHECK_TRUE(csv.find("MGPA") != std::string::npos);

    std::filesystem::remove_all(temp);
}
