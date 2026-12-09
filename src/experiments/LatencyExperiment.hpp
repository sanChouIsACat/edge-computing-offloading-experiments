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

struct LatencyExperimentConfig
{
    TopologyConfig topology;
    SpecSheet specs;
    /// `nodes` is overridden per row; `repeats` is the number of timing runs per cell.
    GraphConfig graph;
    PlacementConfig placement;
    std::uint32_t stationsStart{2};
    std::uint32_t stationsEnd{2};
    std::uint32_t nodeStart{5};
    std::uint32_t nodeEnd{5};
    /// Number of sample points per axis (inclusive linspace).
    std::uint32_t samples{5};
    bool debug{false};
    std::string runName{"run"};
};

struct LatencyCell
{
    std::uint32_t stations{0};
    std::uint32_t nodes{0};
    bool ok{false};
    std::string status;
    double timeMs{0.0};
    double score{0.0};
};

struct LatencyExperimentResult
{
    std::vector<LatencyCell> cells;
    std::filesystem::path experimentDir;
};

/// Runs the placement-latency experiment (MGPA only for now). The heatmap's colour scale is shared by all
/// algorithms; with a single algorithm it is MGPA's own range. `debug` writes per-cell instances.
[[nodiscard]] LatencyExperimentResult runLatencyExperiment(
    const LatencyExperimentConfig& config, const std::filesystem::path& outputRoot);

}
