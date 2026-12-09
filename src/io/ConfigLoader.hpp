#pragma once

#include "core/Specs.hpp"
#include "generators/GraphGenerator.hpp"
#include "generators/TopologyGenerator.hpp"
#include "io/Yaml.hpp"

namespace offline
{

/// The placement parameters shared by every algorithm: beta and gamma in W, plus the critical-value grid.
struct PlacementConfig
{
    Weight beta{0.5};
    Weight hopDecay{0.5};
    Cost alphaBar{1.0};
    Cost bidStep{0.1};

    [[nodiscard]] PaymentConfig payment() const { return PaymentConfig{.alphaBar = alphaBar, .bidStep = bidStep}; }
};

[[nodiscard]] TopologyConfig loadTopologyConfig(const YamlNode& root);
[[nodiscard]] SpecSheet loadSpecSheet(const YamlNode& root);
[[nodiscard]] GraphConfig loadGraphConfig(const YamlNode& root);
[[nodiscard]] PlacementConfig loadPlacementConfig(const YamlNode& specs);

/// Loads a topology/specs/graph triple and validates the cross-file consistency (sink cloud, specs, ...).
struct LoadedTemplates
{
    TopologyConfig topology;
    SpecSheet specs;
    GraphConfig graph;
    PlacementConfig placement;
};

[[nodiscard]] LoadedTemplates loadTemplates(
    const std::filesystem::path& topologyPath,
    const std::filesystem::path& specsPath,
    const std::filesystem::path& graphPath);

}
