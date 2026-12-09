#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "algorithms/ilp/IlpPlacement.hpp"
#include "generators/GraphGenerator.hpp"
#include "generators/TopologyGenerator.hpp"
#include "io/ConfigLoader.hpp"

namespace offline
{

struct GapExperimentConfig
{
    TopologyConfig topology;
    SpecSheet specs;
    GraphConfig graph;
    PlacementConfig placement;
    IlpOptions ilp;
    std::uint32_t stationsStart{2};
    std::uint32_t stationsEnd{2};
    std::uint32_t nodeStart{5};
    std::uint32_t nodeEnd{5};
    std::uint32_t samples{5};
    bool debug{false};
    std::string runName{"run"};
};

struct GapCell
{
    std::uint32_t stations{0};
    std::uint32_t nodes{0};
    bool ok{false};
    std::string status;
    double ilpScore{0.0};
    double mgpaScore{0.0};
    double gap{0.0};
    double ilpMs{0.0};
    double mgpaMs{0.0};
};

struct GapExperimentResult
{
    std::vector<GapCell> cells;
    std::filesystem::path experimentDir;
};

/// Runs the optimal-gap experiment: exact ILP (temporary nodes treated as owned) vs MGPA on the same
/// instance. Writes three heatmaps (ILP score, MGPA score, relative gap) and `gap.csv`.
[[nodiscard]] GapExperimentResult runGapExperiment(
    const GapExperimentConfig& config, const std::filesystem::path& outputRoot);

}
