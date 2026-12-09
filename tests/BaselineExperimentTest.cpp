#include "TestFramework.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "experiments/BaselineExperiment.hpp"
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

LoadedTemplates loadProjectTemplates()
{
    const auto templateDir = std::filesystem::path(OFFLINE_SOURCE_DIR) / "template";
    return loadTemplates(
        templateDir / "topology.yaml", templateDir / "specs.yaml", templateDir / "baseline_graph.yaml");
}

}

TEST_CASE(BaselineExperimentWritesExpectedFiles)
{
    auto templates = loadProjectTemplates();
    templates.graph.nodes = 6;
    templates.graph.repeats = 1;

    const auto temp = std::filesystem::temp_directory_path() / "nes-exps-offline-baseline-test";
    std::filesystem::remove_all(temp);

    BaselineExperimentConfig config{
        .topology = templates.topology,
        .specs = templates.specs,
        .graph = templates.graph,
        .placement = templates.placement,
        .stationsStart = 2,
        .stationsEnd = 4,
        .stationsStep = 2,
        .runName = "test"};
    const auto result = runBaselineExperiment(config, temp / "test");

    CHECK_EQ(result.samples.size(), 2U);
    CHECK_EQ(result.samples[0].stations, 2U);
    CHECK_EQ(result.samples[1].stations, 4U);
    CHECK_TRUE(result.samples[0].ok);
    CHECK_TRUE(result.samples[1].ok);

    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "scores.csv"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "graph.txt"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "2.svg"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "4.svg"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2" / "topology.txt"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2" / "mgpa" / "placement.txt"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2" / "mgpa" / "metrics.csv"));

    const auto svg = readFile(result.experimentDir / "2.svg");
    CHECK_TRUE(svg.find("<svg") != std::string::npos);
    CHECK_TRUE(svg.find("MGPA") != std::string::npos);

    const auto summary = readFile(result.experimentDir / "scores.csv");
    CHECK_TRUE(summary.find("algorithm,stations,score,time_ms,status") != std::string::npos);
    CHECK_TRUE(summary.find("MGPA") != std::string::npos);
    CHECK_TRUE(summary.find(",2,") != std::string::npos);
    CHECK_TRUE(summary.find(",4,") != std::string::npos);

    const auto placement = readFile(result.experimentDir / "stations_2" / "mgpa" / "placement.txt");
    CHECK_TRUE(placement.find("node_1 -> charger_1") != std::string::npos);
    CHECK_TRUE(placement.find("node_6 -> cloud_1") != std::string::npos);

    std::filesystem::remove_all(temp);
}

TEST_CASE(BaselineExperimentAveragesRepeats)
{
    auto templates = loadProjectTemplates();
    templates.graph.nodes = 5;
    templates.graph.repeats = 2;

    const auto temp = std::filesystem::temp_directory_path() / "nes-exps-offline-baseline-repeat-test";
    std::filesystem::remove_all(temp);

    BaselineExperimentConfig config{
        .topology = templates.topology,
        .specs = templates.specs,
        .graph = templates.graph,
        .placement = templates.placement,
        .stationsStart = 2,
        .stationsEnd = 2,
        .stationsStep = 1,
        .runName = "test"};
    const auto result = runBaselineExperiment(config, temp / "test");

    CHECK_EQ(result.samples.size(), 1U);
    CHECK_TRUE(result.samples[0].ok);
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "graph.txt"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "graph_r1.txt"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2" / "mgpa" / "repeat_0" / "placement.txt"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2" / "mgpa" / "repeat_1" / "placement.txt"));
    const auto metrics = readFile(result.experimentDir / "stations_2" / "mgpa" / "metrics.csv");
    CHECK_TRUE(metrics.find("mean") != std::string::npos);
    CHECK_TRUE(metrics.find("repeat_0") == std::string::npos); /// the repeat column contains 0/1, not repeat_0

    std::filesystem::remove_all(temp);
}
