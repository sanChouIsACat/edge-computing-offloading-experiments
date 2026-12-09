#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "generators/GraphGenerator.hpp"
#include "generators/TopologyGenerator.hpp"
#include "io/ConfigLoader.hpp"

namespace offline
{

struct BaselineExperimentConfig
{
    TopologyConfig topology;
    SpecSheet specs;
    GraphConfig graph;
    PlacementConfig placement;
    std::uint32_t stationsStart{2};
    std::uint32_t stationsEnd{2};
    std::uint32_t stationsStep{1};
    std::string runName{"run"};
};

/// One stations sample, averaged over `graph.repeats` placements.
struct BaselineSample
{
    std::uint32_t stations{0};
    bool ok{false};
    std::string status;
    double score{0.0};
    double averageHops{0.0};
    double timeMs{0.0};
    double baselineMs{0.0};
    double knapsackMs{0.0};
    double paymentMs{0.0};
    double paymentTotal{0.0};
};

struct BaselineExperimentResult
{
    std::vector<BaselineSample> samples;
    std::filesystem::path experimentDir;
};

/// Runs the baseline-comparison experiment with MGPA (baselines are added later).
///
/// Layout:
///   <outputRoot>/baseline/graph[_r<repeat>].txt
///   <outputRoot>/baseline/scores.csv
///   <outputRoot>/baseline/<stations>.svg
///   <outputRoot>/baseline/stations_<C>/topology.txt
///   <outputRoot>/baseline/stations_<C>/mgpa/[repeat_<r>/]placement.txt
///   <outputRoot>/baseline/stations_<C>/mgpa/metrics.csv
[[nodiscard]] BaselineExperimentResult runBaselineExperiment(
    const BaselineExperimentConfig& config, const std::filesystem::path& outputRoot);

}
