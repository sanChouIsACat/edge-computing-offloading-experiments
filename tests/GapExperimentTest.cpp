#include "TestFramework.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "experiments/GapExperiment.hpp"
#include "io/ConfigLoader.hpp"
#include "io/Yaml.hpp"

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

TEST_CASE(GapExperimentWritesThreeHeatmapsAndCsv)
{
    const auto templateDir = std::filesystem::path(OFFLINE_SOURCE_DIR) / "template";
    const auto gapRoot = YamlNode::parseFile(templateDir / "gap_graph.yaml");
    auto templates = loadTemplates(
        templateDir / "topology.yaml", templateDir / "specs.yaml", templateDir / "gap_graph.yaml");
    templates.graph.nodes = 5;
    templates.graph.repeats = 1;

    IlpOptions ilp;
    ilp.timeLimitSeconds = 10.0;
    ilp.mipGap = 0.0;

    const auto temp = std::filesystem::temp_directory_path() / "nes-exps-offline-gap-test";
    std::filesystem::remove_all(temp);

    GapExperimentConfig config{
        .topology = templates.topology,
        .specs = templates.specs,
        .graph = templates.graph,
        .placement = templates.placement,
        .ilp = ilp,
        .stationsStart = 2,
        .stationsEnd = 3,
        .nodeStart = 4,
        .nodeEnd = 6,
        .samples = 2,
        .debug = true,
        .runName = "test"};
    const auto result = runGapExperiment(config, temp / "test");

    CHECK_EQ(result.cells.size(), 4U);
    for (const auto& cell : result.cells)
    {
        CHECK_TRUE(cell.ok);
        CHECK_TRUE(cell.gap >= -1e-6);
    }
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "ILP.svg"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "MGPA.svg"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "gap.svg"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "gap.csv"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2_nodes_4" / "ilp" / "placement.txt"));
    CHECK_TRUE(std::filesystem::exists(result.experimentDir / "stations_2_nodes_4" / "mgpa" / "placement.txt"));

    const auto csv = readFile(result.experimentDir / "gap.csv");
    CHECK_TRUE(csv.find("stations,nodes,ilp_score,mgpa_score,gap,ilp_ms,mgpa_ms,status") != std::string::npos);
    CHECK_TRUE(csv.find("MGPA") == std::string::npos); /// the gap CSV has no algorithm column
    const auto file = gapRoot.contains("ilp_time_limit_s");
    CHECK_TRUE(file);

    std::filesystem::remove_all(temp);
}
